#include "llvm/scalar_method.hpp"
#include <stdexcept>

namespace easyc::codegen::llvm_ir::detail {

// ScalarMethod slice: native DLL struct ABI layout, standard type sizing,
// indirect subprogram calls, and address/data-address intrinsics.
ScalarMethod::NativeDllLayout ScalarMethod::nativeDllLayout(u32 type, std::set<u32> &parents) {
    if (!recordType(type)) {
        const string ir = scalarType(type);
        const u32 sz = irBytes(ir);
        u32 natAlign = 4u;
        if (ir == "i8") natAlign = 1u;
        else if (ir == "i16") natAlign = 2u;
        else if (ir == "i32" || ir == "float") natAlign = 4u;
        else if (ir == "i64" || ir == "double") natAlign = 8u;
        else if (ir == "ptr") natAlign = target.pointerBytes();
        return NativeDllLayout{ir, sz, natAlign, {}, false, false};
    }
    records.require(type);
    if (!records.isNativeDllRecord(type) || !parents.insert(type).second) throw Incomplete{};
    const bool defaultNatural = target.is64Bit() || target.isElf();
    const auto packMode = records.dataTypePackMode(type);
    const u32 packLimit = edk::attrs::struct_pack_limit(packMode, defaultNatural);
    NativeDllLayout result;
    result.hasCustomPack = (packMode != edk::attrs::StructPackMode::Default);
    const auto &fields = records.layout(type).fields;
    if (fields.empty()) {
        parents.erase(type);
        result.llvmType = "<{i32}>";
        result.byteSize = 4u;
        result.align = (packLimit == 0u) ? 4u : (std::min)(4u, packLimit);
        return result;
    }
    result.fieldSlots.resize(fields.size(), 0u);
    std::vector<string> members;
    members.reserve(fields.size() * 2u + 1u);
    u32 offset = 0u;
    u32 maxAlign = 1u;
    const u32 ptrBytes = target.pointerBytes();
    for (size_t i = 0; i < fields.size(); ++i) {
        const auto &f = fields[i];
        string elemType;
        u32 elemSize = 0u;
        u32 elemNatAlign = 1u;
        if (f.flags & 2) {
            elemType = "ptr";
            elemSize = ptrBytes;
            elemNatAlign = ptrBytes;
        } else if (recordType(f.type)) {
            auto sub = nativeDllLayout(f.type, parents);
            elemType = std::move(sub.llvmType);
            elemSize = sub.byteSize;
            elemNatAlign = sub.align;
            result.hasCustomPack = result.hasCustomPack || sub.hasCustomPack;
            result.hasPadding = result.hasPadding || sub.hasPadding;
        } else {
            auto scalarLay = nativeDllLayout(f.type, parents);
            elemType = std::move(scalarLay.llvmType);
            elemSize = scalarLay.byteSize;
            elemNatAlign = scalarLay.align;
        }
        string fieldType = elemType;
        u32 fieldSize = elemSize;
        const u32 fieldNatAlign = elemNatAlign;
        if (f.dimensions && !(f.flags & 2)) {
            const u32 count = fixedArray(f.type, f.arrayBounds, f.dimensions).count;
            if (elemSize > 0u && count > (std::numeric_limits<u32>::max)() / elemSize)
                throw Incomplete{};
            fieldType = std::format("[{} x {}]", count, elemType);
            fieldSize = count * elemSize;
        }
        const u32 effAlign = (packLimit == 0u) ? fieldNatAlign : (std::min)(fieldNatAlign, packLimit);
        const u32 pad = (effAlign - (offset % effAlign)) % effAlign;
        if (pad > 0u) {
            members.push_back(std::format("[{} x i8]", pad));
            offset += pad;
            result.hasPadding = true;
        }
        result.fieldSlots[i] = static_cast<u32>(members.size());
        members.push_back(std::move(fieldType));
        offset += fieldSize;
        maxAlign = (std::max)(maxAlign, effAlign);
    }
    const u32 tailPad = (maxAlign - (offset % maxAlign)) % maxAlign;
    if (tailPad > 0u) {
        members.push_back(std::format("[{} x i8]", tailPad));
        offset += tailPad;
        result.hasPadding = true;
    }
    string llvm = "<{";
    for (size_t i = 0; i < members.size(); ++i) {
        if (i) llvm += ", ";
        llvm += members[i];
    }
    llvm += "}>";
    parents.erase(type);
    result.llvmType = std::move(llvm);
    result.byteSize = offset;
    result.align = maxAlign;
    return result;
}

string ScalarMethod::nativeDllType(u32 type, std::set<u32> &parents) {
    return nativeDllLayout(type, parents).llvmType;
}

bool ScalarMethod::isStandardTypeSize(u16 library, u32 command) const {
    return library == 0u && coreReserved(command) == ReservedValue(ReservedCode::StandardTypeSize);
}

ScalarValue ScalarMethod::standardTypeSize(const std::vector<Argument> &args) {
    u32 type = 0;
    if (args.size() == 1) {
        const auto &arg = args.front();
        if (arg.kind == Argument::Kind::Text) {
            auto name = std::string_view(arg.text);
            if (!name.empty() && name.back() == '\0') name.remove_suffix(1);
            const auto record = std::ranges::find(model.dataTypes, name, &program::DataType::name);
            if (record != model.dataTypes.end()) type = record->id;
        } else if (arg.kind == Argument::Kind::Variable && arg.accessors.empty()) {
            if (const auto local = locals.find(arg.id); local != locals.end() && !local->second.isArray())
                type = local->second.type;
            else if (const auto global = globals.find(arg.id); global != globals.end() && !global->second.isArray())
                type = global->second.type;
        }
    }
    if (!type || type == abi::sdt_all || (recordType(type) && !records.isNativeDllRecord(type)))
        throw std::runtime_error("取数据类型标准尺寸需要一个已声明的自定义数据类型名称或有固定类型的非数组变量。");
    std::set<u32> parents;
    const auto lay = nativeDllLayout(type, parents);
    return {u32(abi::sdt_int), to_string(lay.byteSize)};
}

bool ScalarMethod::isSpecLibrary(u16 library) const {
    if (library == 0u || library >= model.libraries.size()) return false;
    const auto &desc = model.libraries[library];
    return edk::attrs::ascii_iequals(desc.guid, "A512548E76954B6E92C21055517615B0") ||
           edk::attrs::ascii_iequals(desc.file, "spec");
}

std::optional<bool> ScalarMethod::pointerCommand(u16 library, u32 command) const {
    if (library == 0u) {
        const u16 res = coreReserved(command);
        if (res == ReservedValue(ReservedCode::GetAddress) ||
            res == ReservedValue(ReservedCode::GetVarAddress))
            return false;
        if (res == ReservedValue(ReservedCode::GetDataAddress) ||
            res == ReservedValue(ReservedCode::GetVarDataAddress))
            return true;
    }
    if (handlerEnc != edk::attrs::BoundaryEncoding::Utf8 && isSpecLibrary(library)) {
        if (command == 1u) return false;  // spec.取变量地址
        if (command == 3u) return true;   // spec.取变量数据地址 (UTF-16 i16 NUL safe)
    }
    return std::nullopt;
}

bool ScalarMethod::isSubprogramAddress(u16 library, u32 command) const {
    const auto *info = command::FindBuiltinCommand(library, command);
    if (info && info->reserved == ReservedValue(ReservedCode::GetSubprogramAddress)) return true;
    if (handlerEnc != edk::attrs::BoundaryEncoding::Utf8 && isSpecLibrary(library) && command == 2u)
        return true;  // spec.取子程序地址
    return false;
}

bool ScalarMethod::indirectScalar(u32 type) const {
    return integerRange(type).bits || type == abi::sdt_bool || type == abi::sdt_sub_ptr ||
           type == abi::sdt_float || type == abi::sdt_double || type == abi::sdt_date_time;
}

ScalarValue ScalarMethod::callSubprogram(const std::vector<Argument> &args) {
    if (args.empty() || (args.size() > 1 && !absentArgument(args[1])))
        throw std::runtime_error("调用子程序需要入口地址，第二个参数必须留空。");
    const program::Handler *directTarget = nullptr;
    if (args.front().kind == Argument::Kind::Constant &&
        args.front().token == TokenByte(Token::SubprogramAddress) &&
        args.front().accessors.empty()) {
        directTarget = model.FindHandler(args.front().id);
    } else if (args.front().kind == Argument::Kind::Call && args.front().receiver.empty() &&
               isSubprogramAddress(args.front().library, args.front().command) &&
               args.front().args.size() == 1 &&
               args.front().args[0].kind == Argument::Kind::Constant &&
               args.front().args[0].token == TokenByte(Token::SubprogramAddress) &&
               args.front().args[0].accessors.empty()) {
        directTarget = model.FindHandler(args.front().args[0].id);
    }
    if (directTarget) {
        const auto *directOwner = model.FindAssembly(directTarget->assembly);
        if (!directOwner || directOwner->IsClass())
            throw std::runtime_error("调用子程序不能直接调用类方法。");
        if (isAsyncHandler(*directTarget, input))
            throw std::runtime_error("调用子程序不能直接调用 @异步 子程序。");
        if (isFallibleHandler(*directTarget, input))
            throw std::runtime_error("调用子程序不能直接调用 @可错误 子程序。");
        if (directTarget->resultType &&
            !indirectScalar(directTarget->resultType) && !ownedType(directTarget->resultType))
            throw std::runtime_error("调用子程序的被调用子程序返回值仅支持基本数据类型（数值、逻辑型、日期时间型、子程序指针、文本型或字节集）。");
        for (const auto &p : directTarget->argumentVariables) {
            const bool isByValText = p.type == abi::sdt_text && !(p.flags & (2u | 8u));
            if ((p.flags & 4u) || (indirectParam(p) && !isByValText) ||
                (!isByValText && !indirectScalar(p.type)))
                throw std::runtime_error("调用子程序直接调用的子程序形参仅支持按值传递的基本标量或文本型。");
        }
    }
    std::vector<const Argument *> callArgs;
    if (args.size() > 3) {
        callArgs.reserve(args.size() - 3);
        for (size_t i = 3; i < args.size(); ++i) {
            if (!absentArgument(args[i])) callArgs.push_back(&args[i]);
        }
    }
    if (directTarget && callArgs.size() != directTarget->argumentVariables.size()) {
        throw std::runtime_error(std::format(
            "调用子程序直接调用“{}”时传递的参数数量不匹配（期望 {} 个，实际 {} 个）。",
            directTarget->name, directTarget->argumentVariables.size(), callArgs.size()));
    }
    string parameters;
    for (size_t i = callArgs.size(); i-- > 0;) {
        const auto &arg = *callArgs[i];
        if (const auto slot = peekVariableSlotType(arg); slot && slot->second)
            throw std::runtime_error("调用子程序的实参不能为数组变量。");
        auto value = expr(arg);
        if (value.type == abi::kJsonDataType)
            throw std::runtime_error("调用子程序的实参不能为 JSON 类型。");
        string parameter;
        if (directTarget) {
            const auto &param = directTarget->argumentVariables[i];
            if (param.type == abi::sdt_text) {
                if (value.type != abi::sdt_text)
                    throw std::runtime_error("调用子程序直接调用文本型形参时，实参必须为文本型。");
                string textPtr = value.ir;
                if (handlerEnc != edk::attrs::BoundaryEncoding::Utf8) {
                    // directTarget 的 @easy_subptr_* 入口始终接收 UTF-8 裸 char*。
                    textPtr = decodeBoundaryText(value.ir, handlerEnc);
                    temporaries.push_back(textPtr);
                }
                const auto isNull = w.value("icmp eq ptr " + textPtr + ", null");
                const auto safeText = w.value("select i1 " + isNull + ", ptr @easy_empty_text, ptr " + textPtr);
                parameter = "ptr " + safeText;
            } else if (indirectScalar(value.type)) {
                if (value.type != param.type)
                    value = cast(std::move(value), param.type);
                parameter = string(scalarType(param.type)) + " " + value.ir;
            } else if (value.type == abi::sdt_bin) {
                const string payload = dllBinaryPayload(value.ir);
                if (param.type == abi::sdt_sub_ptr) {
                    parameter = "ptr " + payload;
                } else if (integerRange(param.type).bits) {
                    const string intTy = scalarType(param.type);
                    parameter = intTy + " " + w.value("ptrtoint ptr " + payload + " to " + intTy);
                } else {
                    throw std::runtime_error("调用子程序传递字节集实参时，目标形参必须为整数或指针类型。");
                }
            } else {
                throw std::runtime_error("调用子程序的实参仅支持基本数据类型（数值、逻辑型、日期时间型、子程序指针、文本型或字节集）。");
            }
        } else {
            if (indirectScalar(value.type)) {
                parameter = string(scalarType(value.type)) + " " + value.ir;
            } else if (value.type == abi::sdt_text) {
                // 与标准 DLL / 回调 ABI 及 &子程序 包装 thunk（@easy_subptr_*）保持一致：传递裸 char*/wchar_t*，空文本归一化为空串常量。
                const char *emptySym = (handlerEnc == edk::attrs::BoundaryEncoding::Utf16)
                    ? "@easy_empty_utf16"
                    : "@easy_empty_text";
                const auto isNull = w.value("icmp eq ptr " + value.ir + ", null");
                const auto safeText = w.value("select i1 " + isNull + ", ptr " + emptySym + ", ptr " + value.ir);
                parameter = "ptr " + safeText;
            } else if (value.type == abi::sdt_bin) {
                // 与 DLL 及 spec.调用子程序 一致：传递字节集数据区首地址（空字节集传 null）。
                parameter = "ptr " + dllBinaryPayload(value.ir);
            } else {
                throw std::runtime_error("调用子程序的实参仅支持基本数据类型（数值、逻辑型、日期时间型、子程序指针、文本型或字节集）。");
            }
        }
        parameters = parameters.empty() ? parameter : parameter + ", " + parameters;
    }
    std::optional<Local> resultSlot;
    u32 resultType = 0;
    if (args.size() > 2 && !absentArgument(args[2])) {
        const auto result = address(args[2]);
        if (result.isArray())
            throw std::runtime_error("调用子程序的结果不能为数组变量。");
        if (result.type == abi::sdt_bin)
            throw std::runtime_error("调用子程序的结果变量不能为字节集型。");
        if (result.type == abi::kJsonDataType)
            throw std::runtime_error("调用子程序的结果变量不能为 JSON 类型。");
        if (!indirectScalar(result.type) && result.type != abi::sdt_text)
            throw std::runtime_error("调用子程序的结果仅支持数值、逻辑型、日期时间型、子程序指针或文本型变量。");
        resultType = result.type;
        resultSlot = result;
    }
    if (resultSlot && directTarget) {
        if (directTarget->resultType == 0)
            throw std::runtime_error("被调用子程序没有返回值，不能提供结果接收变量。");
        if (resultType == abi::sdt_text && directTarget->resultType != abi::sdt_text)
            throw std::runtime_error("调用子程序的结果变量为文本型时，被调用子程序必须返回文本型。");
        if (resultType != abi::sdt_text && directTarget->resultType == abi::sdt_text)
            throw std::runtime_error("调用子程序的被调用子程序返回文本型，结果变量类型不匹配。");
    }
    auto calleePtr = expr(args.front());
    if (calleePtr.type != abi::sdt_sub_ptr)
        calleePtr = cast(cast(std::move(calleePtr), platformUInt), abi::sdt_sub_ptr);
    const string before = block, invoke = fresh("indirect_call"), done = fresh("indirect_done");
    const auto valid = w.value("icmp ne ptr " + calleePtr.ir + ", null");
    w.line("br i1 " + valid + ", label %" + invoke + ", label %" + done);
    label(invoke);
    const char *callCc = directTarget ? records.handlerCallingConvention(*directTarget) : userCallingConvention();
    const string decParams = directTarget ? records.decorateHandlerArgs(*directTarget, parameters) : parameters;
    const u32 callRetTypeId = directTarget ? directTarget->resultType : resultType;
    const string callRetTy = userReturnType(callRetTypeId);
    const string call = string("call ") + callCc +
                        callRetTy + " " + calleePtr.ir + "(" + decParams + ")";
    if (callRetTypeId != 0) {
        const auto rawVal = w.value(call);
        guardHostCall();
        if (resultSlot) {
            if (resultType == abi::sdt_text) {
                const string clonedPtr = (directTarget && handlerEnc != edk::attrs::BoundaryEncoding::Utf8)
                    ? encodeBoundaryText(rawVal, "0", handlerEnc)
                    : copyValue({u32(abi::sdt_text), rawVal});
                temporaries.push_back(clonedPtr);
                storeValue(*resultSlot, {u32(abi::sdt_text), clonedPtr}, /*allowMove=*/true);
            } else {
                string loadedVal = rawVal;
                if (x86RegisterFloatReturn(callRetTypeId))
                    loadedVal = w.value("bitcast " + callRetTy + " " + rawVal + " to " + scalarType(callRetTypeId));
                if (directTarget && callRetTypeId != resultType) {
                    if (callRetTypeId == abi::sdt_bin && integerRange(resultType).bits) {
                        loadedVal = w.value("ptrtoint ptr " + loadedVal + " to " + scalarType(resultType));
                    } else if (callRetTypeId == abi::sdt_bin && resultType == abi::sdt_sub_ptr) {
                        // already ptr
                    } else {
                        loadedVal = cast({callRetTypeId, loadedVal}, resultType).ir;
                    }
                }
                w.line("store " + string(scalarType(resultType)) + " " + loadedVal + ", ptr " + resultSlot->ptr + ", align 1");
            }
        }
    } else {
        w.line(call);
        guardHostCall();
    }
    const auto invoked = block;
    w.line("br label %" + done);
    label(done);
    return {u32(abi::sdt_bool), w.value("phi i32 [ 0, %" + before + " ], [ 1, %" + invoked + " ]")};
}

ScalarValue ScalarMethod::subprogramAddress(const std::vector<Argument> &args) {
    if (args.size() != 1)
        throw std::runtime_error("取子程序地址需要一个子程序指针参数。");
    auto value = expr(args.front());
    if (value.type != abi::sdt_sub_ptr)
        throw std::runtime_error("取子程序地址需要一个子程序指针参数。");
    return cast(std::move(value), platformUInt);
}

ScalarValue ScalarMethod::pointerIntrinsic(const std::vector<Argument> &args, bool data) {
    if (args.size() != 1)
        throw std::runtime_error("取地址和取数据地址需要一个参数。");
    const auto &arg = args.front();
    string ptr;
    u32 type = 0;
    bool array = false;
    if (arg.kind == Argument::Kind::Variable && !unitProperty(arg)) {
        const auto slot = address(arg);
        ptr = slot.ptr;
        type = slot.type;
        array = slot.isArray();
    } else {
        using Kind = Argument::Kind;
        const bool isConst = arg.accessors.empty() &&
            (arg.kind == Kind::Constant || arg.kind == Kind::Number ||
             arg.kind == Kind::UInt64 || arg.kind == Kind::Boolean ||
             arg.kind == Kind::DateTime || arg.kind == Kind::Text ||
             arg.kind == Kind::ByteSet || arg.token == TokenByte(Token::ArrayLiteralBegin) ||
             arg.token == TokenByte(Token::SdkTypeElement));
        if (!isConst)
            throw std::runtime_error("取地址和取数据地址需要可取址的变量、数组或常量。");
        const auto value = expr(arg);
        type = value.type;
        if (!value.ir.empty() && value.ir.front() == '%') {
            ptr = "%" + fresh("addr_const_slot");
            entry << "  " << ptr << " = alloca " << string(scalarType(type)) << ", align " << stackAlign() << "\n";
            w.line("store " + string(scalarType(type)) + " " + value.ir + ", ptr " + ptr + ", align 1");
        } else {
            ptr = "@easy_address_constant_" + to_string(addressConstants.size());
            addressConstants.push_back(ptr + " = private constant " +
                                       string(scalarType(type)) + " " + value.ir + "\n");
        }
    }
    if (data && (array || type == abi::sdt_bin || type == abi::sdt_text)) {
        ptr = w.value("load ptr, ptr " + ptr + ", align 1");
        if (array) {
            const auto count = w.value("call i32 @easy_array_length(ptr " + ptr + ")");
            const auto empty = w.value("icmp eq i32 " + count + ", 0");
            const auto safe = w.value("select i1 " + empty + ", ptr @easy_empty_binary, ptr " + ptr);
            const auto rank = w.value("load i32, ptr " + safe + ", align 1");
            const auto dims = w.value("add i32 " + rank + ", 1");
            const auto first = w.value("getelementptr i32, ptr " + safe + ", i32 " + dims);
            ptr = w.value("select i1 " + empty + ", ptr null, ptr " + first);
        } else if (type == abi::sdt_bin) {
            const auto safe = w.value("call ptr @easy_binary_or_empty(ptr " + ptr + ")");
            const auto length = w.value("getelementptr i32, ptr " + safe + ", i32 1");
            const auto size = w.value("load i32, ptr " + length + ", align 1");
            const auto empty = w.value("icmp eq i32 " + size + ", 0");
            const auto first = w.value("getelementptr i32, ptr " + safe + ", i32 2");
            ptr = w.value("select i1 " + empty + ", ptr null, ptr " + first);
        } else if (type == abi::sdt_text) {
            const auto nil = w.value("icmp eq ptr " + ptr + ", null");
            if (handlerEnc == edk::attrs::BoundaryEncoding::Utf16) {
                const auto safe = w.value("select i1 " + nil + ", ptr @easy_empty_utf16, ptr " + ptr);
                const auto first = w.value("load i16, ptr " + safe + ", align 1");
                const auto empty = w.value("icmp eq i16 " + first + ", 0");
                ptr = w.value("select i1 " + empty + ", ptr null, ptr " + safe);
            } else {
                const auto safe = w.value("select i1 " + nil + ", ptr @easy_empty_text, ptr " + ptr);
                const auto first = w.value("load i8, ptr " + safe + ", align 1");
                const auto empty = w.value("icmp eq i8 " + first + ", 0");
                ptr = w.value("select i1 " + empty + ", ptr null, ptr " + safe);
            }
        }
    }
    return {platformUInt, w.value("ptrtoint ptr " + ptr + " to " + string(scalarType(platformUInt)))};
}

} // namespace easyc::codegen::llvm_ir::detail
