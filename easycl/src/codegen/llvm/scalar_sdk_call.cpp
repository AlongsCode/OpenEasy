#include "llvm/scalar_method.hpp"
#include "easyc/util/text.hpp"
#include <stdexcept>

namespace easyc::codegen::llvm_ir::detail {

bool ScalarMethod::absentArgument(const Argument &a) {
    return eobjparse::program::IsAbsentArgument(a);
}

// The FNE receives the same C adapter as a form event, never a raw
// stdcall procedure or the standalone text-argument thunk.
const abi::event_info2 &ScalarMethod::memberEvent(const abi::lib_info &lib, u32 command, std::string_view symbol) {
    symbol.remove_prefix(project::kMemberEventPrefix.size());
    const auto *end = symbol.data() + symbol.size();
    unsigned owner{}, index{};
    auto [sep, ec] = std::from_chars(symbol.data(), end, owner);
    if (ec != std::errc{} || sep == end || *sep != '_' || !lib.m_pDataType ||
        lib.m_nDataTypeCount <= 0 || owner >= u32(lib.m_nDataTypeCount)) throw Incomplete{};
    auto [last, error] = std::from_chars(sep + 1, end, index);
    const auto &type = lib.m_pDataType[owner];
    if (error != std::errc{} || last != end || type.m_nEventCount <= 0 || index >= u32(type.m_nEventCount) ||
        !type.m_pEventBegin || !abi::HasFlag(type.m_pEventBegin->m_dwState, abi::EventState::Version2) ||
        type.m_nCmdCount <= 0 || !type.m_pnCmdsIndex ||
        !std::ranges::contains(std::span(type.m_pnCmdsIndex, type.m_nCmdCount), int(command))) throw Incomplete{};
    const auto &event = type.m_pEventBegin[index];
    if (event.m_dtRetDataType || u32(event.m_nArgCount) > abi::kMaxEvent2ArgCount ||
        (event.m_nArgCount && !event.m_pEventArgInfo)) throw Incomplete{};
    return event;
}

ScalarValue ScalarMethod::universalEventAddress(const Argument& arg, u16 library, const abi::event_info2 *event) {
    const auto* callee = arg.kind == Argument::Kind::Constant &&
        arg.token == TokenByte(Token::SubprogramAddress) ? model.FindHandler(arg.id) : nullptr;
    auto valueType = [](u32 t) {
        return t == abi::sdt_int || t == abi::sdt_bool || t == abi::sdt_double;
    };
    if (!callee || isAsyncHandler(*callee, input) || isFallibleHandler(*callee, input) ||
        edk::ids::AssemblyKindOf(callee->assembly) == edk::ids::AssemblyKind::Class ||
        (callee->resultType && !valueType(callee->resultType)) ||
        callee->argumentVariables.size() > abi::kMaxEvent2ArgCount ||
        std::ranges::any_of(callee->argumentVariables, [&](const auto& v) {
            const bool sdkObject = event && sdkTypeInfo(v.type) && recordType(v.type);
            return v.dimensions || (v.flags & (2 | 4 | 8)) ||
                   (v.type && v.type != abi::sdt_text && !valueType(v.type) && !sdkObject);
        }))
        throw std::runtime_error(event ? "对象事件需要同步子程序地址，参数须为按值传递的标量、文本或本库对象" :
                                 "组件签名事件需要同步子程序地址，参数须为标量值或文本，返回值须为标量或空");
    if (event) {
        if (callee->resultType || callee->argumentVariables.size() != size_t(event->m_nArgCount))
            throw std::runtime_error("对象事件回调的参数个数不匹配或有返回值");
        for (int i = 0; i < event->m_nArgCount; ++i) {
            const auto actual = callee->argumentVariables[i].type;
            const auto& expected = event->m_pEventArgInfo[i];
            if (abi::HasFlag(expected.m_dwState, abi::EventArgState::ByRef) ||
                (actual ? actual : abi::sdt_int) != sdkQualified(expected.m_dtDataType, library) ||
                (recordType(actual) && expected.m_dtDataType != (actual & 0xffffu)))
                throw std::runtime_error(std::format("对象事件回调第 {} 个参数的类型不匹配", i + 1));
            if (recordType(actual)) records.require(actual);
        }
    }
    records.requireMethod(arg.id);
    const u32 eventCp = libraryTranscodeCp(library);
    records.universalEventMethods.insert(arg.id);
    records.universalEventBindings.emplace(arg.id, eventCp);
    return {static_cast<u32>(abi::sdt_sub_ptr), "@" + scalarName(arg.id) + eventAdapterSuffix(eventCp)};
}

ScalarValue ScalarMethod::sdk(u16 library, u32 command, const std::vector<Argument> &args, std::optional<u32> arrayResult, const Argument *receiver,
                    const ScalarValue *assigned) {
    if (library == 0 && (command == kJsonFromStructCmd || command == kJsonToStructCmd) && receiver && !arrayResult) {
        return jsonStructCall(command, args, receiver);
    }
    if (library >= libraries.size() || !libraries[library] ||
        command >= static_cast<u32>(libraries[library]->m_nCmdCount))
        throw Incomplete{};
    const char *symbol = nullptr;
    if (!isDynamicLink()) {
        if (!symbols[library]) {
            const auto libName = library < model.libraries.size() && !model.libraries[library].name.empty()
                ? model.libraries[library].name
                : std::format("库{}", library);
            throw std::runtime_error(std::format("错误：支持库“{}”未提供用于静态链接的静态库", libName));
        }
        symbol = symbols[library][command];
        if (reinterpret_cast<uintptr_t>(symbol) < 0x10000 || !*symbol) {
            const auto libName = library < model.libraries.size() && !model.libraries[library].name.empty()
                ? model.libraries[library].name
                : std::format("库{}", library);
            throw std::runtime_error(std::format("错误：支持库“{}”未提供命令 0x{:X} 的静态链接符号", libName, command));
        }
    }
    const auto &info = libraries[library]->m_pBeginCmdInfo[command];
    if (records.hostBoundary && library == 0 && info.m_szEgName && std::string_view(info.m_szEgName) == "SetErrorManger")
        throw std::runtime_error("AAR 中不能更换宿主错误处理程序");
    Argument implicit;
    if (info.m_shtCategory == -1 && !receiver) {
        const auto *owner = model.FindAssembly(method.assembly);
        if (!owner || !units.contains(owner->owner)) throw Incomplete{};
        const auto formName = currentFormName(owner->owner);
        const auto cmdName = (info.m_szName && *info.m_szName)
            ? text::DecodeLibraryText(info.m_szName, libraries[library]->m_nLanguage)
            : std::format("命令{}", command);
        const auto warning = std::format(
            "警告(D1011): 省略窗口名隐式调用根窗口方法“{}”，建议指定明确窗口对象（如“{}.{} ()”）。 {}",
            cmdName, formName, cmdName, statementLocation(currentRow ? currentRow->offset : runtimeOffset));
        if (std::ranges::find(records.warnings, warning) == records.warnings.end())
            records.warnings.push_back(warning);
        implicit.kind = Argument::Kind::Variable;
        implicit.id = owner->owner;
        receiver = &implicit;
    }
    if ((library == 0 && command::FindBuiltinCommand(0, command)) || (info.m_shtCategory < 0 && !receiver) ||
        (info.returns_array() != arrayResult.has_value()) || info.m_nArgCount < 0 || (!args.empty() && (!info.m_nArgCount || !info.m_pBeginArgInfo)) ||
        (args.size() > static_cast<size_t>(info.m_nArgCount) && !info.accepts_extra_arguments()))
        throw Incomplete{};
    if (library == 0 && !receiver && !arrayResult && handlerEnc == edk::attrs::BoundaryEncoding::Utf8 &&
        info.m_szEgName && std::ranges::none_of(args, [](const Argument &a) { return a.kind == Argument::Kind::Empty; })) {
        const std::string_view eg(info.m_szEgName);
        if (command == 48 && eg == "bnot" && args.size() == 1) {
            auto v = cast(expr(args[0], abi::sdt_int), abi::sdt_int);
            return {static_cast<u32>(abi::sdt_int), w.value("xor i32 " + v.ir + ", -1")};
        }
        if (((command == 49 && eg == "band") || (command == 50 && eg == "bor") || (command == 51 && eg == "bxor")) &&
            args.size() >= 2) {
            const char *op = command == 49 ? "and i32 " : command == 50 ? "or i32 " : "xor i32 ";
            auto acc = cast(expr(args[0], abi::sdt_int), abi::sdt_int).ir;
            for (size_t i = 1; i < args.size(); ++i) {
                auto rhs = cast(expr(args[i], abi::sdt_int), abi::sdt_int).ir;
                acc = w.value(string(op) + acc + ", " + rhs);
            }
            return {static_cast<u32>(abi::sdt_int), acc};
        }
        if (((command == 638 && eg == "shl") || (command == 639 && eg == "shr")) && args.size() == 2) {
            auto lhs = cast(expr(args[0], abi::sdt_int), abi::sdt_int).ir;
            auto cnt = cast(expr(args[1], abi::sdt_int), abi::sdt_int).ir;
            auto ok = w.value("icmp ult i32 " + cnt + ", 32");
            auto safeCnt = w.value("select i1 " + ok + ", i32 " + cnt + ", i32 0");
            auto shifted = w.value(string(command == 638 ? "shl i32 " : "lshr i32 ") + lhs + ", " + safeCnt);
            return {static_cast<u32>(abi::sdt_int), w.value("select i1 " + ok + ", i32 " + shifted + ", i32 0")};
        }
        if (command == 101 && eg == "BinLen" && args.size() == 1) {
            auto v = cast(expr(args[0]), abi::sdt_bin);
            auto bin = w.value("call ptr @easy_binary_or_empty(ptr " + v.ir + ")");
            auto lenPtr = w.value("getelementptr i32, ptr " + bin + ", i32 1");
            return {static_cast<u32>(abi::sdt_int), w.value("load i32, ptr " + lenPtr + ", align 1")};
        }
    }
    const u32 libCp = (handlerEnc != edk::attrs::BoundaryEncoding::Utf8) ? 0u : libraryTranscodeCp(library);
    const string buf = "%" + fresh("args"), ret = "%" + fresh("result");
    const auto count = args.size() + (receiver ? 1 : 0);
    entry << "  " << buf << " = alloca [" << count << " x %MDATA_INF], align " << stackAlign() << "\n"
          << "  " << ret << " = alloca %MDATA_INF, align " << stackAlign() << "\n";
    w.line("store %MDATA_INF zeroinitializer, ptr " + ret + ", align 1");
    auto argumentInfo = [&](size_t i) -> const abi::arg_info & {
        return info.m_pBeginArgInfo[(std::min)(i, static_cast<size_t>(info.m_nArgCount - 1))];
    };
    auto isStatementArgument = [&](size_t i) {
        return sdkQualified(argumentInfo(i).m_dtType, library) == abi::sdt_statement ||
               (info.m_wReserved == 0x83EC && i >= 2 && i % 2 == 0);
    };
    // Native E precomputes direct DLL operands in source order, then builds
    // the support-library argument vector in reverse order.
    std::vector<std::optional<ScalarValue>> dllResults(args.size());
    for (size_t i = 0; i < args.size(); ++i) {
        const auto &operand = args[i];
        if (operand.kind == Argument::Kind::Call && operand.library == 0xfffd && !isStatementArgument(i))
            dllResults[i] = expr(operand);
    }
    std::vector<string> sdkTempTexts;
    std::vector<string> sdkTempTextArrays;
    struct SdkTempMData { string tempPtr, tagIr; };
    std::vector<SdkTempMData> sdkTempMDatas;
    struct SdkSlotWriteBack { string slotPtr, tmpSlot; };
    std::vector<SdkSlotWriteBack> sdkTextWriteBacks;
    std::vector<SdkSlotWriteBack> sdkArrayWriteBacks;
    std::vector<string> sdkAnyWriteBacks;
    struct SdkRecordWriteBack { u32 type; string slotPtr, tmpSlot; bool isArray; };
    std::vector<SdkRecordWriteBack> sdkRecordWriteBacks;
    struct SdkScalarWriteBack { u32 slotType, argType; string slotPtr, tmpSlot; };
    std::vector<SdkScalarWriteBack> sdkScalarWriteBacks;
    const size_t firstArgument = pendingArguments.size();
    for (size_t i = args.size(); i-- > 0;) {
        const auto &arg = argumentInfo(i);
        const bool pointerInput = library == 0 && i == 0 &&
            (command == 579 || command == 580 || (command >= 663 && command <= 665) ||
             (target.is64Bit() && (command == 214 || (command >= 302 && command <= 304) ||
                            (command >= 329 && command <= 331) || (command >= 653 && command <= 655))));
        const bool fileHandleInput = i == 0 && (command == 158 || (command >= 160 && command <= 175));
        const bool messageInput = (command == 333 || command == 334) && (i == 1 || i == 2);
        auto argType = pointerInput ? platformUInt : sdkQualified(arg.m_dtType,library);
        if (library == 0 && target.is64Bit()) {
            if (messageInput) argType = i == 1 ? platformUInt : platformInt;
            if (fileHandleInput || (command == 581 && i == 1)) argType = platformUInt;
        }
        auto p = w.value("getelementptr %MDATA_INF, ptr " + buf + ", i32 " + to_string(i + (receiver ? 1 : 0)));
        w.line("store %MDATA_INF zeroinitializer, ptr " + p + ", align 1");
        if (!assigned && absentArgument(args[i])) {
            if (!abi::HasFlag(arg.m_dwState, abi::ArgState::DefaultValueEmpty))
                throw Incomplete{};
            continue;
        }
        // 通用静态反射传参（ArgState::ReceiveStructDesc）：向任意第三方支持库传递 %EasyStructArg*
        if (abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveStructDesc)) {
            const bool wantsByRef = abi::HasFlag(
                arg.m_dwState,
                abi::ArgState::ReceiveVar | abi::ArgState::ReceiveVarArray |
                abi::ArgState::ReceiveVarOrArray | abi::ArgState::ReceiveVarOrOther);
            const bool allowsArray = abi::HasFlag(
                arg.m_dwState,
                abi::ArgState::ReceiveArrayData | abi::ArgState::ReceiveVarArray |
                abi::ArgState::ReceiveVarOrArray | abi::ArgState::ReceiveAllType);
            u32 structType = 0u;
            string dataPtr;
            u32 sflags = 0u;
            if (args[i].kind == Argument::Kind::Variable && !units.contains(args[i].id) &&
                !unitProperty(args[i]) && !splitJsonSubscript(args[i])) {
                auto slot = address(args[i]);
                if (edk::ids::KindByte(slot.type) != 0x41u) {
                    throw std::runtime_error("支持库反射参数必须传入自定义数据类型或自定义数据类型数组。");
                }
                if (slot.isArray() && !allowsArray) {
                    throw std::runtime_error("该支持库反射参数不接受数组变量，请传入单个自定义数据类型变量。");
                }
                structType = slot.type;
                if (slot.isArray()) sflags |= edk::reflect::Raw(edk::reflect::StructArgFlags::IsArray);
                if (wantsByRef) {
                    sflags |= edk::reflect::Raw(edk::reflect::StructArgFlags::ByRef);
                    dataPtr = slot.ptr;
                } else {
                    dataPtr = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                }
            } else {
                if (abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveVar | abi::ArgState::ReceiveVarArray |
                                                abi::ArgState::ReceiveVarOrArray)) {
                    throw std::runtime_error("该支持库反射参数需要传入自定义数据类型变量（参考传参）。");
                }
                auto v = expr(args[i]);
                if (edk::ids::KindByte(v.type) != 0x41u) {
                    throw std::runtime_error("支持库反射参数必须传入自定义数据类型。");
                }
                structType = v.type;
                dataPtr = v.ir;
            }
            records.require(structType);
            const string descGlobal = records.requireStructDesc(structType);
            const u32 structArgSize = 2u * target.pointerBytes() + 16u;
            const string sarg = "%" + fresh("sarg");
            entry << "  " << sarg << " = alloca %EasyStructArg, align " << stackAlign() << "\n";
            auto f0 = w.value("getelementptr %EasyStructArg, ptr " + sarg + ", i32 0, i32 0");
            w.line("store ptr " + descGlobal + ", ptr " + f0 + ", align 1");
            auto f1 = w.value("getelementptr %EasyStructArg, ptr " + sarg + ", i32 0, i32 1");
            w.line("store ptr " + dataPtr + ", ptr " + f1 + ", align 1");
            auto f2 = w.value("getelementptr %EasyStructArg, ptr " + sarg + ", i32 0, i32 2");
            w.line("store i32 " + to_string(edk::reflect::kReflectAbiVersion) + ", ptr " + f2 + ", align 1");
            auto f3 = w.value("getelementptr %EasyStructArg, ptr " + sarg + ", i32 0, i32 3");
            w.line("store i32 " + to_string(structArgSize) + ", ptr " + f3 + ", align 1");
            auto f4 = w.value("getelementptr %EasyStructArg, ptr " + sarg + ", i32 0, i32 4");
            w.line("store i32 " + to_string(static_cast<i32>(structType)) + ", ptr " + f4 + ", align 1");
            auto f5 = w.value("getelementptr %EasyStructArg, ptr " + sarg + ", i32 0, i32 5");
            w.line("store i32 " + to_string(static_cast<i32>(sflags)) + ", ptr " + f5 + ", align 1");
            const char *ptrIntTy = target.is64Bit() ? "i64" : "i32";
            const u32 ptrTag = target.is64Bit() ? abi::sdt_uint64 : abi::sdt_uint32;
            auto iv = w.value("ptrtoint ptr " + sarg + " to " + ptrIntTy);
            w.line("store " + string(ptrIntTy) + " " + iv + ", ptr " + p + ", align 1");
            auto tag = w.value("getelementptr %MDATA_INF, ptr " + p + ", i32 0, i32 1");
            w.line("store i32 " + to_string(static_cast<int>(ptrTag)) + ", ptr " + tag + ", align 1");
            continue;
        }
        // Fixed 5.9, 41E3FC and 42660D: repeated field/value pairs in the database
        // replacement command also accept a statement in each value position.
        const bool statement = isStatementArgument(i);
        if (statement && args[i].kind == Argument::Kind::Call &&
            (args[i].token == TokenByte(Token::CallExpression) ||
             args[i].token == TokenByte(Token::CallExpressionVariant))) {
            statementArgument(args[i], p);
            continue;
        }
        const auto returnedArray = sdkArrayResultType(args[i]);
        if ((returnedArray || args[i].token == TokenByte(Token::ArrayLiteralBegin)) &&
            abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveArrayData | abi::ArgState::ReceiveAllType)) {
            const auto element = argType != abi::sdt_all ? argType :
                                 returnedArray ? *returnedArray : literalArrayType(args[i]);
            auto slot = arrayArgument(element,&args[i]);
            pendingArguments.push_back({element, slot, true});
            auto array = w.value("load ptr, ptr " + slot + ", align 1");
            if (libCp != 0u && element == abi::sdt_text) {
                records.usedBoundaryEncoding = true;
                auto nativeArr = w.value("call ptr @easy_boundary_text_array_transcode(ptr " + array +
                                         ", i32 " + to_string(libCp) + ", i1 false)");
                sdkTempTextArrays.push_back(nativeArr);
                array = nativeArr;
            } else if (libCp != 0u && records.recordContainsText(element)) {
                records.requireTranscode(element);
                w.line("call void @" + recordOp("rec_array_transcode", element) + "(ptr " + array +
                       ", i32 " + to_string(libCp) + ", i1 false)");
            }
            w.line("store ptr " + array + ", ptr " + p + ", align 1");
            auto tag = w.value("getelementptr %MDATA_INF, ptr " + p + ", i32 0, i32 1");
            const auto type = element | (abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveAllType) ? abi::dt_is_ary : 0u);
            w.line("store i32 " + to_string(type) + ", ptr " + tag + ", align 1");
            continue;
        }
        if (abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveVarArray | abi::ArgState::ReceiveVarOrArray |
                                        abi::ArgState::ReceiveArrayData | abi::ArgState::ReceiveAllType) &&
            args[i].kind == Argument::Kind::Variable && !units.contains(args[i].id) && !unitProperty(args[i]) &&
            !splitJsonSubscript(args[i])) {
            auto array = address(args[i]);
            if (array.isArray()) {
                if (argType != abi::sdt_all && argType != array.type) throw Incomplete{};
                bool reference = abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveVarArray | abi::ArgState::ReceiveVarOrArray);
                string pointer;
                if (libCp != 0u && array.type == abi::sdt_text) {
                    records.usedBoundaryEncoding = true;
                    auto curArr = w.value("load ptr, ptr " + array.ptr + ", align 1");
                    auto nativeArr = w.value("call ptr @easy_boundary_text_array_transcode(ptr " + curArr +
                                             ", i32 " + to_string(libCp) + ", i1 false)");
                    if (reference) {
                        auto tmpSlot = "%" + fresh("sdk_tarr_ref");
                        entry << "  " << tmpSlot << " = alloca ptr, align " << stackAlign() << "\n";
                        w.line("store ptr " + nativeArr + ", ptr " + tmpSlot + ", align 1");
                        pointer = tmpSlot;
                        sdkArrayWriteBacks.push_back({array.ptr, tmpSlot});
                    } else {
                        pointer = nativeArr;
                        sdkTempTextArrays.push_back(nativeArr);
                    }
                } else if (libCp != 0u && records.recordContainsText(array.type)) {
                    records.requireTranscode(array.type);
                    records.arrays.try_emplace(array.type);
                    auto nativeArr = w.value("call ptr @" + recordOp("copy_array", array.type) + "(ptr " + array.ptr + ")");
                    w.line("call void @" + recordOp("rec_array_transcode", array.type) + "(ptr " + nativeArr +
                           ", i32 " + to_string(libCp) + ", i1 false)");
                    auto tmpSlot = "%" + fresh("sdk_rarr_tmp");
                    entry << "  " << tmpSlot << " = alloca ptr, align " << stackAlign() << "\n";
                    w.line("store ptr " + nativeArr + ", ptr " + tmpSlot + ", align 1");
                    if (reference) {
                        pointer = tmpSlot;
                        sdkRecordWriteBacks.push_back({array.type, array.ptr, tmpSlot, true});
                    } else {
                        pointer = nativeArr;
                        pendingArguments.push_back({array.type, tmpSlot, true});
                    }
                } else {
                    pointer = reference ? array.ptr : w.value("load ptr, ptr " + array.ptr + ", align 1");
                }
                w.line("store ptr " + pointer + ", ptr " + p + ", align 1");
                auto tag = w.value("getelementptr %MDATA_INF, ptr " + p + ", i32 0, i32 1");
                auto t = array.type | (abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveAllType | abi::ArgState::ReceiveVarOrArray) ? abi::dt_is_ary : 0u);
                w.line("store i32 " + to_string(t) + ", ptr " + tag + ", align 1");
                continue;
            }
        }
        if (abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveVarArray | abi::ArgState::ReceiveArrayData)) throw Incomplete{};
        u32 type;
        size_t next = 0;
        const auto *unit = unitReference(args[i],next);
        if (unit && next == args[i].accessors.size()) {
            const auto &ref = *unit;
            if (abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveVar | abi::ArgState::ReceiveVarOrArray) ||
                (argType != abi::sdt_all && argType != ref.type && !((argType == 0x10003 || isCoreMenu(argType)) && windowUnitType(ref.type))))
                throw Incomplete{};
            type = ref.type;
            w.line("store i64 " + to_string((static_cast<u64>(ref.unit) << 32) | ref.form) +
                   ", ptr " + p + ", align 1");
        } else if (abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveVar | abi::ArgState::ReceiveVarOrArray) ||
            (abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveVarOrOther) && args[i].kind == Argument::Kind::Variable && !unitProperty(args[i]) && !splitJsonSubscript(args[i]))) {
            auto slot = address(args[i]);
            if (slot.isArray())
                throw Incomplete{};
            // 旧 32 位工程常用 整数型 变量接 64 位支持库的 指针型 参考参数（如 EThread::启动线程 的 线程句柄），
            // 用临时目标宽度槽中转并在返回后写回，避免 64 位库往 32 位变量地址越界写入。
            const bool ptrIntCompat =
                argType != abi::sdt_all && argType != slot.type &&
                (argType == platformUInt || argType == platformInt) &&
                (integerRange(slot.type).bits == 32 || integerRange(slot.type).bits == 64);
            if (argType != abi::sdt_all && argType != slot.type && !ptrIntCompat)
                throw Incomplete{};
            type = (ptrIntCompat ? argType : slot.type) |
                (abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveVarOrOther) ? abi::dt_is_var : 0u);
            if (ptrIntCompat) {
                if (target.is64Bit() && integerRange(slot.type).bits < 64) {
                    const auto cmdName = (info.m_szName && *info.m_szName)
                        ? text::DecodeLibraryText(info.m_szName, libraries[library]->m_nLanguage)
                        : std::format("命令{}", command);
                    const auto argName = (arg.m_szName && *arg.m_szName)
                        ? text::DecodeLibraryText(arg.m_szName, libraries[library]->m_nLanguage)
                        : std::format("参数{}", i + 1);
                    const auto expectedType = argType == platformUInt ? "平台正整数型" : "平台整数型";
                    const auto actualType = program::BuiltinTypeName(slot.type);
                    const auto warning = std::format(
                        "警告(D1010): 隐式整数窄化可能丢失高位，x64 下将 32 位“{}”变量传给库命令“{}”的指针宽度参考参数“{}”（{}），建议改用“{}”。 {}",
                        actualType.empty() ? "整数型" : actualType, cmdName, argName, expectedType, expectedType,
                        statementLocation(currentRow ? currentRow->offset : runtimeOffset));
                    if (std::ranges::find(records.warnings, warning) == records.warnings.end())
                        records.warnings.push_back(warning);
                }
                const string argIr = scalarType(argType);
                const string slotIr = scalarType(slot.type);
                auto curVal = w.value("load " + slotIr + ", ptr " + slot.ptr + ", align 1");
                auto widened = cast({slot.type, curVal}, argType);
                auto tmpSlot = "%" + fresh("sdk_ptr_ref");
                entry << "  " << tmpSlot << " = alloca " << argIr << ", align " << stackAlign() << "\n";
                w.line("store " + argIr + " " + widened.ir + ", ptr " + tmpSlot + ", align 1");
                w.line("store ptr " + tmpSlot + ", ptr " + p + ", align 1");
                sdkScalarWriteBacks.push_back({slot.type, argType, slot.ptr, tmpSlot});
            } else if (libCp != 0u && slot.type == abi::sdt_text) {
                records.usedBoundaryEncoding = true;
                auto cur = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                auto nativeStr = w.value("call ptr @easy_dll_utf8_to_cp(ptr " + cur + ", i32 " + to_string(libCp) + ", i32 0)");
                auto tmpSlot = "%" + fresh("sdk_text_ref");
                entry << "  " << tmpSlot << " = alloca ptr, align " << stackAlign() << "\n";
                w.line("store ptr " + nativeStr + ", ptr " + tmpSlot + ", align 1");
                w.line("store ptr " + tmpSlot + ", ptr " + p + ", align 1");
                sdkTextWriteBacks.push_back({slot.ptr, tmpSlot});
            } else if (libCp != 0u && slot.type == abi::sdt_all) {
                records.usedBoundaryEncoding = true;
                w.line("call void @easy_boundary_any_transcode_slot(ptr " + slot.ptr + ", i32 " + to_string(libCp) + ", i1 false)");
                w.line("store ptr " + slot.ptr + ", ptr " + p + ", align 1");
                sdkAnyWriteBacks.push_back(slot.ptr);
            } else if (libCp != 0u && records.recordContainsText(slot.type)) {
                records.requireTranscode(slot.type);
                auto curObj = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                auto nativeObj = w.value("call ptr @" + recordOp("copy", slot.type) + "(ptr " + curObj + ")");
                w.line("call void @" + recordOp("rec_transcode", slot.type) + "(ptr " + nativeObj +
                       ", i32 " + to_string(libCp) + ", i1 false)");
                auto tmpSlot = "%" + fresh("sdk_rec_ref");
                entry << "  " << tmpSlot << " = alloca ptr, align " << stackAlign() << "\n";
                w.line("store ptr " + nativeObj + ", ptr " + tmpSlot + ", align 1");
                w.line("store ptr " + tmpSlot + ", ptr " + p + ", align 1");
                sdkRecordWriteBacks.push_back({slot.type, slot.ptr, tmpSlot, false});
            } else {
                w.line("store ptr " + slot.ptr + ", ptr " + p + ", align 1");
            }
        } else {
            const std::string_view egName = info.m_szEgName ? info.m_szEgName : "";
            const bool adapter = argType == abi::sdt_sub_ptr &&
                ((i == 2 && egName == "BindTypedEvent") || (i == 0 && egName == "BindCloseRequest")) &&
                libraries[library]->m_szGuid &&
                edk::runtime::same_id(libraries[library]->m_szGuid, abi::kAlGuiLibraryGuid);
            const auto *event = receiver && i == 0 && project::BindsMemberEvent(info)
                ? &memberEvent(*libraries[library], command, egName) : nullptr;
            auto v = assigned ? *assigned : (adapter || event) ? universalEventAddress(args[i], library, event) :
                     dllResults[i] ? *dllResults[i] : expr(args[i]);
            if (statement && (v.type & 0xc0000000u) != 0x80000000u) throw Incomplete{};
            if (!statement && argType != abi::sdt_all)
                v = cast(v, argType);
            type = v.type;
            if (type == abi::sdt_all) {
                w.line("call void @easy_store_any(ptr " + p + ", %easy_any " + v.ir + ")");
                if (libCp != 0u) {
                    records.usedBoundaryEncoding = true;
                    auto tmp = w.value("call ptr @easy_boundary_mdata_utf8_to_cp(ptr " + p + ", i32 " + to_string(libCp) + ")");
                    auto tagPtr = w.value("getelementptr %MDATA_INF, ptr " + p + ", i32 0, i32 1");
                    auto tagVal = w.value("load i32, ptr " + tagPtr + ", align 1");
                    sdkTempMDatas.push_back({tmp, tagVal});
                }
                continue;
            }
            if (libCp != 0u && type == abi::sdt_text) {
                records.usedBoundaryEncoding = true;
                auto nativeStr = w.value("call ptr @easy_dll_utf8_to_cp(ptr " + v.ir + ", i32 " + to_string(libCp) + ", i32 0)");
                sdkTempTexts.push_back(nativeStr);
                auto empty = w.value("icmp eq ptr " + nativeStr + ", null");
                v.ir = w.value("select i1 " + empty + ", ptr @easy_empty_text, ptr " + nativeStr);
            } else if (libCp != 0u && records.recordContainsText(type)) {
                records.requireTranscode(type);
                auto nativeObj = w.value("call ptr @" + recordOp("copy", type) + "(ptr " + v.ir + ")");
                w.line("call void @" + recordOp("rec_transcode", type) + "(ptr " + nativeObj +
                       ", i32 " + to_string(libCp) + ", i1 false)");
                auto tmpSlot = "%" + fresh("sdk_rec_val");
                entry << "  " << tmpSlot << " = alloca ptr, align " << stackAlign() << "\n";
                w.line("store ptr " + nativeObj + ", ptr " + tmpSlot + ", align 1");
                pendingArguments.push_back({type, tmpSlot, false});
                v.ir = nativeObj;
            } else if (ownedType(type)) {
                auto empty = w.value("icmp eq ptr " + v.ir + ", null");
                v.ir = w.value("select i1 " + empty + ", ptr " +
                               (type == abi::sdt_text ? "@easy_empty_text" : "@easy_empty_binary") + ", ptr " + v.ir);
            }
            w.line("store " + string(scalarType(type)) + " " + v.ir + ", ptr " + p + ", align 1");
        }
        auto tag = w.value("getelementptr %MDATA_INF, ptr " + p + ", i32 0, i32 1");
        const auto base = type & ~abi::dt_is_var;
        if (base == platformInt || base == platformUInt) {
            const auto fundamental = base == platformInt ? (target.is64Bit() ? abi::sdt_int64 : abi::sdt_int) :
                                                           (target.is64Bit() ? abi::sdt_uint64 : abi::sdt_uint32);
            type = fundamental | (type & abi::dt_is_var);
        }
        w.line("store i32 " + to_string(static_cast<int>(type)) + ", ptr " + tag + ", align 1");
    }
    if (receiver) {
        size_t next = 0;
        const auto *unit = unitReference(*receiver,next);
        u32 type;
        string payload;
        if (unit && next == receiver->accessors.size()) {
            type = unit->type;
            payload = "i64 " + to_string((u64(unit->unit) << 32) | unit->form);
        } else if (receiver->kind == Argument::Kind::Variable && !unitProperty(*receiver)) {
            auto slot = address(*receiver);
            if (!recordType(slot.type) && !windowUnitType(slot.type)) throw Incomplete{};
            type = slot.type;
            const string ty = scalarType(type);
            payload = ty + " " + w.value("load " + ty + ", ptr " + slot.ptr + ", align 1");
        } else {
            // 链式 SDK 调用或临时对象接收者（如 Excel工作簿.取单元格对象().读对象型属性("Borders", ).写属性(...)）
            auto val = expr(*receiver);
            if (!recordType(val.type) && !windowUnitType(val.type)) throw Incomplete{};
            type = val.type;
            payload = string(scalarType(type)) + " " + val.ir;
        }
        w.line("store %MDATA_INF zeroinitializer, ptr " + buf + ", align 1");
        w.line("store " + payload + ", ptr " + buf + ", align 1");
        auto tag = w.value("getelementptr %MDATA_INF, ptr " + buf + ", i32 0, i32 1");
        w.line("store i32 " + to_string(type) + ", ptr " + tag + ", align 1");
    }
    usedCommands.emplace(library, command);
    if (isDynamicLink()) {
        w.line(std::format("call void @easy_dyn_call_lib_cmd(i32 {}, i32 {}, ptr {}, i32 {}, ptr {})",
                           library, command, ret, count, buf));
    } else {
        const string name = "\"" + llvmBytes(symbol) + "\"";
        commands.insert(name);
        w.line("call void @" + name + "(ptr " + ret + ", i32 " + to_string(count) + ", ptr " + buf + ")");
    }
    captureSourceType();
    emitReleaseArguments(firstArgument);
    pendingArguments.resize(firstArgument);
    for (const auto &tmp : sdkTempTexts)
        w.line("call void @easy_boundary_free_text(ptr " + tmp + ")");
    for (const auto &arr : sdkTempTextArrays)
        w.line("call void @easy_boundary_free_text_array(ptr " + arr + ")");
    for (const auto &md : sdkTempMDatas)
        w.line("call void @easy_boundary_mdata_release_temp(ptr " + md.tempPtr + ", i32 " + md.tagIr + ")");
    for (const auto &wb : sdkTextWriteBacks) {
        auto after = w.value("load ptr, ptr " + wb.tmpSlot + ", align 1");
        auto utf8New = w.value("call ptr @easy_dll_cp_to_utf8(ptr " + after + ", i32 " + to_string(libCp) + ")");
        w.line("call void @easy_boundary_free_text(ptr " + after + ")");
        auto oldUtf8 = w.value("load ptr, ptr " + wb.slotPtr + ", align 1");
        w.line("call void @easy_boundary_free_text(ptr " + oldUtf8 + ")");
        w.line("store ptr " + utf8New + ", ptr " + wb.slotPtr + ", align 1");
    }
    for (const auto &wb : sdkArrayWriteBacks) {
        auto after = w.value("load ptr, ptr " + wb.tmpSlot + ", align 1");
        auto utf8New = w.value("call ptr @easy_boundary_text_array_transcode(ptr " + after +
                               ", i32 " + to_string(libCp) + ", i1 true)");
        w.line("call void @easy_boundary_free_text_array(ptr " + after + ")");
        auto oldUtf8 = w.value("load ptr, ptr " + wb.slotPtr + ", align 1");
        w.line("call void @easy_boundary_free_text_array(ptr " + oldUtf8 + ")");
        w.line("store ptr " + utf8New + ", ptr " + wb.slotPtr + ", align 1");
    }
    for (const auto &anySlot : sdkAnyWriteBacks)
        w.line("call void @easy_boundary_any_transcode_slot(ptr " + anySlot + ", i32 " + to_string(libCp) + ", i1 true)");
    for (const auto &wb : sdkRecordWriteBacks) {
        auto after = w.value("load ptr, ptr " + wb.tmpSlot + ", align 1");
        if (wb.isArray) {
            w.line("call void @" + recordOp("rec_array_transcode", wb.type) + "(ptr " + after +
                   ", i32 " + to_string(libCp) + ", i1 true)");
            w.line("call void @" + recordOp("release_array", wb.type) + "(ptr " + wb.slotPtr + ")");
        } else {
            w.line("call void @" + recordOp("rec_transcode", wb.type) + "(ptr " + after +
                   ", i32 " + to_string(libCp) + ", i1 true)");
            w.line("call void @" + recordOp("release", wb.type) + "(ptr " + wb.slotPtr + ")");
        }
        w.line("store ptr " + after + ", ptr " + wb.slotPtr + ", align 1");
    }
    for (const auto &wb : sdkScalarWriteBacks) {
        const string argIr = scalarType(wb.argType);
        const string slotIr = scalarType(wb.slotType);
        auto after = w.value("load " + argIr + ", ptr " + wb.tmpSlot + ", align 1");
        auto narrowed = cast({wb.argType, after}, wb.slotType);
        w.line("store " + slotIr + " " + narrowed.ir + ", ptr " + wb.slotPtr + ", align 1");
    }
    if (abi::HasFlag(info.m_wState, abi::CommandState::Async)) {
        guardHostCall();
        auto tid = w.value("load i64, ptr " + ret + ", align 1");
        const u32 realType = sdkQualified(info.m_dtRetValType, library);
        if (suppressAutoAwait) {
            return {abi::sdt_int64, tid};
        }
        return awaitTaskHandle(tid, realType, abi::HasFlag(info.m_wState, abi::CommandState::Fallible));
    }
    if (arrayResult) {
        if (sdkQualified(info.m_dtRetValType,library) != *arrayResult) throw Incomplete{};
        if (libCp != 0u && *arrayResult == abi::sdt_text) {
            records.usedBoundaryEncoding = true;
            auto nativeArr = w.value("load ptr, ptr " + ret + ", align 1");
            auto utf8Arr = w.value("call ptr @easy_boundary_text_array_transcode(ptr " + nativeArr +
                                   ", i32 " + to_string(libCp) + ", i1 true)");
            w.line("call void @easy_boundary_free_text_array(ptr " + nativeArr + ")");
            w.line("store ptr " + utf8Arr + ", ptr " + ret + ", align 1");
        } else if (libCp != 0u && records.recordContainsText(*arrayResult)) {
            records.requireTranscode(*arrayResult);
            auto retArr = w.value("load ptr, ptr " + ret + ", align 1");
            w.line("call void @" + recordOp("rec_array_transcode", *arrayResult) + "(ptr " + retArr +
                   ", i32 " + to_string(libCp) + ", i1 true)");
        }
        if (records.hostBoundary) {
            if (recordType(*arrayResult)) records.require(*arrayResult);
            records.arrays.try_emplace(*arrayResult);
        pendingArguments.push_back({*arrayResult, ret, true});
        guardHostCall();
        pendingArguments.pop_back();
        }
        return {*arrayResult, w.value("load ptr, ptr " + ret + ", align 1")};
    }
    if (!info.m_dtRetValType) {
        guardHostCall();
        return {0, {}};
    }
    auto type = sdkQualified(info.m_dtRetValType,library);
    if (library == 0) {
        if (command == 215 || (target.is64Bit() && (command == 156 || command == 157 || command == 213 ||
            command == 280 || command == 306 || command == 566 || command == 652)))
            type = platformUInt;
        if (target.is64Bit() && command == 333) type = platformInt;
    }
    if (libCp != 0u && type == abi::sdt_text) {
        records.usedBoundaryEncoding = true;
        auto nativeStr = w.value("load ptr, ptr " + ret + ", align 1");
        auto utf8Str = w.value("call ptr @easy_dll_cp_to_utf8(ptr " + nativeStr + ", i32 " + to_string(libCp) + ")");
        w.line("call void @easy_boundary_free_text(ptr " + nativeStr + ")");
        temporaries.push_back(utf8Str);
        guardHostCall();
        return {type, utf8Str};
    }
    if (libCp != 0u && type == abi::sdt_all) {
        records.usedBoundaryEncoding = true;
        w.line("call void @easy_boundary_mdata_cp_to_utf8_inplace(ptr " + ret + ", i32 " + to_string(libCp) + ", i1 true)");
    }
    auto value = type == abi::sdt_all ? w.value("call %easy_any @easy_load_any(ptr " + ret + ")") :
                 w.value("load " + string(scalarType(type)) + ", ptr " + ret + ", align 1");
    if (libCp != 0u && records.recordContainsText(type)) {
        records.requireTranscode(type);
        w.line("call void @" + recordOp("rec_transcode", type) + "(ptr " + value +
               ", i32 " + to_string(libCp) + ", i1 true)");
    }
    if (ownedType(type)) temporaries.push_back(value);
    if (type == abi::sdt_all)
        trackAnyTemporary(value);
    if (recordType(type)) {
        records.require(type);
        recordTemporaries.push_back({type, ret, value});
    }
    guardHostCall();
    return {type, value};
}

} // namespace easyc::codegen::llvm_ir::detail
