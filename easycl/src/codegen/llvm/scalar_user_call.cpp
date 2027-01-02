#include "llvm/scalar_method.hpp"
#include <format>
#include <stdexcept>

namespace easyc::codegen::llvm_ir::detail {

// ScalarMethod: 内存读写内建与用户子程序调用。
bool ScalarMethod::isReadMemPodScalar(u32 type) const {
    if (indirectScalar(type)) return true;
    if (const auto *sdk = sdkTypeInfo(type); sdk && abi::HasFlag(sdk->m_dwState, abi::DataTypeState::Enum))
        return true;
    return false;
}

std::optional<std::pair<u32, bool>> ScalarMethod::peekVariableSlotType(const Argument &a) {
    if (a.kind != Argument::Kind::Variable || units.contains(a.id) || unitProperty(a) ||
        splitJsonSubscript(a))
        return std::nullopt;
    u32 type = 0u;
    bool isArr = false;
    const auto &scope = locals.contains(a.id) ? locals : globals;
    if (auto it = scope.find(a.id); it != scope.end()) {
        type = it->second.type;
        isArr = it->second.isArray();
    } else if (edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class) {
        if (records.isSelf(a.id, method)) {
            type = method.assembly;
        } else {
            const auto &fields = records.layout(method.assembly).fields;
            auto fit = std::ranges::find(fields, a.id, &program::Variable::id);
            if (fit == fields.end()) return std::nullopt;
            type = fit->type;
            isArr = !fit->arrayBounds.empty();
        }
    } else {
        return std::nullopt;
    }
    for (size_t i = 0; i < a.accessors.size();) {
        const auto &acc = a.accessors[i];
        if (acc.kind == Argument::Kind::Index) {
            while (i < a.accessors.size() && a.accessors[i].kind == Argument::Kind::Index) ++i;
            if (isArr) {
                isArr = false;
            } else if (type == abi::sdt_bin) {
                type = abi::sdt_byte;
            } else {
                return std::nullopt;
            }
        } else if (acc.kind == Argument::Kind::Member) {
            if (isArr || !recordType(type)) return std::nullopt;
            const auto &fields = records.layout(type).fields;
            auto it = std::ranges::find(fields, acc.id, &program::Variable::id);
            if (it == fields.end() && input.savedNames) {
                const auto &names = input.savedNames->savedNames;
                auto saved = std::ranges::find(names, acc.id, &eobjparse::sections::SavedNameEntry::id);
                if (saved != names.end() && !saved->name.empty()) {
                    it = std::ranges::find_if(fields, [&](const auto &f) {
                        return edk::attrs::ascii_iequals(f.name, saved->name);
                    });
                }
            }
            if (it == fields.end()) return std::nullopt;
            type = it->type;
            isArr = !it->arrayBounds.empty();
            ++i;
        } else {
            return std::nullopt;
        }
    }
    return std::pair<u32, bool>{type, isArr};
}

ScalarValue ScalarMethod::readMemIntrinsic(const std::vector<Argument> &args) {
    if (args.size() < 2 || args.size() > 3 || absentArgument(args[0]) || absentArgument(args[1])) {
        throw CompilationError({std::format(
            "错误(10048): “读自内存”需要内存区域指针和目标变量两个必填参数。 {}",
            currentRow ? statementLocation(currentRow->offset) : std::string())});
    }
    const auto &targetArg = args[1];
    if (targetArg.kind != Argument::Kind::Variable || units.contains(targetArg.id) ||
        unitProperty(targetArg) || splitJsonSubscript(targetArg)) {
        throw CompilationError({std::format(
            "错误(10051): “读自内存”库命令的参数“目标变量”需要直接提供数组或非数组变量。 {}",
            currentRow ? statementLocation(currentRow->offset) : std::string())});
    }
    auto rawAddr = cast(expr(args[0]), platformUInt);
    auto rawPtr = w.value("inttoptr " + string(scalarType(platformUInt)) + " " + rawAddr.ir + " to ptr");
    auto slot = address(targetArg);
    const bool hasCap = args.size() >= 3 && !absentArgument(args[2]);
    const string capIr = hasCap ? cast(expr(args[2]), abi::sdt_int).ir : string("-1");

    const string okSlot = "%" + fresh("rm_ok");
    entry << "  " << okSlot << " = alloca i32, align 4\n";
    w.line("store i32 0, ptr " + okSlot + ", align 4");

    auto nonNull = w.value("icmp ne ptr " + rawPtr + ", null");
    string valid = nonNull;
    if (hasCap) {
        auto capUnlim = w.value("icmp eq i32 " + capIr + ", -1");
        auto capPos = w.value("icmp sgt i32 " + capIr + ", 0");
        auto capValid = w.value("or i1 " + capUnlim + ", " + capPos);
        valid = w.value("and i1 " + nonNull + ", " + capValid);
    }
    const string doRead = fresh("rm_body"), done = fresh("rm_done");
    w.line("br i1 " + valid + ", label %" + doRead + ", label %" + done);
    label(doRead);

    if (!slot.isArray() && records.isNativeDllRecord(slot.type)) {
        records.require(slot.type);
        std::set<u32> parents;
        const auto lay = nativeDllLayout(slot.type, parents);
        auto managedObj = w.value("load ptr, ptr " + slot.ptr + ", align 1");
        auto isObjNull = w.value("icmp eq ptr " + managedObj + ", null");
        const string preAlloc = block;
        const string allocBlk = fresh("rm_rec_alloc"), readyBlk = fresh("rm_rec_ready");
        w.line("br i1 " + isObjNull + ", label %" + allocBlk + ", label %" + readyBlk);
        label(allocBlk);
        w.line("call void @" + recordOp("new", slot.type) + "(ptr " + slot.ptr + ")");
        auto newObj = w.value("load ptr, ptr " + slot.ptr + ", align 1");
        w.line("br label %" + readyBlk);
        label(readyBlk);
        auto liveObj = w.value("phi ptr [ " + managedObj + ", %" + preAlloc + " ], [ " + newObj + ", %" + allocBlk + " ]");
        string scratch;
        if (!hasCap) {
            dllFields(slot.type, liveObj, rawPtr, /*unpack=*/true, scratch, handlerEnc);
        } else {
            const string tmp = "%" + fresh("rm_rec_tmp");
            entry << "  " << tmp << " = alloca " << lay.llvmType
                  << ", align " << (std::max)(4u, lay.align) << "\n";
            const string szStr = to_string(lay.byteSize);
            w.line("call void @llvm.memset.p0.i32(ptr " + tmp + ", i8 0, i32 " + szStr + ", i1 false)");
            auto capNeg = w.value("icmp slt i32 " + capIr + ", 0");
            auto capOver = w.value("icmp sgt i32 " + capIr + ", " + szStr);
            auto useFull = w.value("or i1 " + capNeg + ", " + capOver);
            auto copyBytes = w.value("select i1 " + useFull + ", i32 " + szStr + ", i32 " + capIr);
            w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + tmp + ", ptr " + rawPtr + ", i32 " + copyBytes + ", i1 false)");
            dllFields(slot.type, liveObj, tmp, /*unpack=*/true, scratch, handlerEnc);
        }
        if (!scratch.empty())
            w.line("call void @easy_free_dll_scratch(ptr " + scratch + ")");
        w.line("store i32 1, ptr " + okSlot + ", align 4");
        w.line("br label %" + done);
    } else if (slot.isArray() && records.isNativeDllRecord(slot.type)) {
        records.require(slot.type);
        std::set<u32> parents;
        const auto lay = nativeDllLayout(slot.type, parents);
        auto array = w.value("load ptr, ptr " + slot.ptr + ", align 1");
        auto count = w.value("call i32 @easy_array_length(ptr " + array + ")");
        auto hasElems = w.value("icmp sgt i32 " + count + ", 0");
        const string arrLive = fresh("rm_rarr_live");
        w.line("br i1 " + hasElems + ", label %" + arrLive + ", label %" + done);
        label(arrLive);
        auto rank = w.value("load i32, ptr " + array + ", align 1");
        auto hdr = w.value("add i32 " + rank + ", 1");
        auto elements = w.value("getelementptr i32, ptr " + array + ", i32 " + hdr);
        string scratch;
        if (!hasCap) {
            dllRecordArray(slot.type, elements, rawPtr, count, /*unpack=*/true, scratch, handlerEnc);
        } else {
            auto totalBytes = w.value("mul i32 " + count + ", " + to_string(lay.byteSize));
            auto capNonNeg = w.value("icmp sge i32 " + capIr + ", 0");
            auto capLt = w.value("icmp slt i32 " + capIr + ", " + totalBytes);
            auto needClamp = w.value("and i1 " + capNonNeg + ", " + capLt);
            const string clampBlk = fresh("rm_rarr_clamp"), directBlk = fresh("rm_rarr_direct"),
                         afterArr = fresh("rm_rarr_after");
            w.line("br i1 " + needClamp + ", label %" + clampBlk + ", label %" + directBlk);
            label(clampBlk);
            auto tmpBuf = w.value("call ptr @krnl_MMalloc(i32 " + totalBytes + ")");
            w.line("call void @llvm.memset.p0.i32(ptr " + tmpBuf + ", i8 0, i32 " + totalBytes + ", i1 false)");
            w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + tmpBuf + ", ptr " + rawPtr + ", i32 " + capIr + ", i1 false)");
            dllRecordArray(slot.type, elements, tmpBuf, count, /*unpack=*/true, scratch, handlerEnc);
            w.line("call void @krnl_MFree(ptr " + tmpBuf + ")");
            w.line("br label %" + afterArr);
            label(directBlk);
            dllRecordArray(slot.type, elements, rawPtr, count, /*unpack=*/true, scratch, handlerEnc);
            w.line("br label %" + afterArr);
            label(afterArr);
        }
        if (!scratch.empty())
            w.line("call void @easy_free_dll_scratch(ptr " + scratch + ")");
        w.line("store i32 1, ptr " + okSlot + ", align 4");
        w.line("br label %" + done);
    } else if (!slot.isArray() && isReadMemPodScalar(slot.type)) {
        const u32 sz = irBytes(scalarType(slot.type));
        const string szStr = to_string(sz);
        if (!hasCap) {
            w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + slot.ptr + ", ptr " + rawPtr + ", i32 " + szStr + ", i1 false)");
        } else {
            auto capNonNeg = w.value("icmp sge i32 " + capIr + ", 0");
            auto capLt = w.value("icmp slt i32 " + capIr + ", " + szStr);
            auto partial = w.value("and i1 " + capNonNeg + ", " + capLt);
            const string partBlk = fresh("rm_pod_part"), fullBlk = fresh("rm_pod_full"),
                         afterPod = fresh("rm_pod_after");
            w.line("br i1 " + partial + ", label %" + partBlk + ", label %" + fullBlk);
            label(partBlk);
            w.line("call void @llvm.memset.p0.i32(ptr " + slot.ptr + ", i8 0, i32 " + szStr + ", i1 false)");
            w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + slot.ptr + ", ptr " + rawPtr + ", i32 " + capIr + ", i1 false)");
            w.line("br label %" + afterPod);
            label(fullBlk);
            w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + slot.ptr + ", ptr " + rawPtr + ", i32 " + szStr + ", i1 false)");
            w.line("br label %" + afterPod);
            label(afterPod);
        }
        w.line("store i32 1, ptr " + okSlot + ", align 4");
        w.line("br label %" + done);
    } else if (slot.isArray() && isReadMemPodScalar(slot.type)) {
        const u32 elemBytes = irBytes(scalarType(slot.type));
        auto array = w.value("load ptr, ptr " + slot.ptr + ", align 1");
        auto count = w.value("call i32 @easy_array_length(ptr " + array + ")");
        auto hasElems = w.value("icmp sgt i32 " + count + ", 0");
        const string parrLive = fresh("rm_parr_live");
        w.line("br i1 " + hasElems + ", label %" + parrLive + ", label %" + done);
        label(parrLive);
        auto rank = w.value("load i32, ptr " + array + ", align 1");
        auto hdr = w.value("add i32 " + rank + ", 1");
        auto data = w.value("getelementptr i32, ptr " + array + ", i32 " + hdr);
        string totalBytes = (elemBytes == 1u)
            ? count
            : w.value("mul i32 " + count + ", " + to_string(elemBytes));
        string copyBytes = totalBytes;
        if (hasCap) {
            auto capNonNeg = w.value("icmp sge i32 " + capIr + ", 0");
            auto capLt = w.value("icmp slt i32 " + capIr + ", " + totalBytes);
            auto useCap = w.value("and i1 " + capNonNeg + ", " + capLt);
            copyBytes = w.value("select i1 " + useCap + ", i32 " + capIr + ", i32 " + totalBytes);
        }
        w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + data + ", ptr " + rawPtr + ", i32 " + copyBytes + ", i1 false)");
        w.line("store i32 1, ptr " + okSlot + ", align 4");
        w.line("br label %" + done);
    } else if (!slot.isArray() && slot.type == abi::sdt_bin) {
        if (hasCap) {
            auto capPos = w.value("icmp sgt i32 " + capIr + ", 0");
            const string binAlloc = fresh("rm_bin_alloc"), binExist = fresh("rm_bin_exist");
            w.line("br i1 " + capPos + ", label %" + binAlloc + ", label %" + binExist);
            label(binAlloc);
            auto allocSz = w.value("add i32 " + capIr + ", 8");
            auto newBin = w.value("call ptr @krnl_MMalloc(i32 " + allocSz + ")");
            w.line("store i32 1, ptr " + newBin + ", align 1");
            auto lenPtr = w.value("getelementptr i32, ptr " + newBin + ", i32 1");
            w.line("store i32 " + capIr + ", ptr " + lenPtr + ", align 1");
            auto payload = w.value("getelementptr i8, ptr " + newBin + ", i32 8");
            w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + payload + ", ptr " + rawPtr + ", i32 " + capIr + ", i1 false)");
            auto oldBin = w.value("load ptr, ptr " + slot.ptr + ", align 1");
            w.line("call void @krnl_MFree(ptr " + oldBin + ")");
            w.line("store ptr " + newBin + ", ptr " + slot.ptr + ", align 1");
            w.line("store i32 1, ptr " + okSlot + ", align 4");
            w.line("br label %" + done);
            label(binExist);
        }
        auto oldBin = w.value("load ptr, ptr " + slot.ptr + ", align 1");
        auto hasOld = w.value("icmp ne ptr " + oldBin + ", null");
        const string binHasOld = fresh("rm_bin_old"), binCopyOld = fresh("rm_bin_copy");
        w.line("br i1 " + hasOld + ", label %" + binHasOld + ", label %" + done);
        label(binHasOld);
        auto lenPtr = w.value("getelementptr i32, ptr " + oldBin + ", i32 1");
        auto oldLen = w.value("load i32, ptr " + lenPtr + ", align 1");
        auto hasLen = w.value("icmp sgt i32 " + oldLen + ", 0");
        w.line("br i1 " + hasLen + ", label %" + binCopyOld + ", label %" + done);
        label(binCopyOld);
        auto payload = w.value("getelementptr i8, ptr " + oldBin + ", i32 8");
        w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + payload + ", ptr " + rawPtr + ", i32 " + oldLen + ", i1 false)");
        w.line("store i32 1, ptr " + okSlot + ", align 4");
        w.line("br label %" + done);
    } else {
        throw CompilationError({std::format(
            "错误(10052): “读自内存”的目标变量仅支持基本数值/逻辑/指针类型、字节集、字节型/数值数组或自定义数据类型。 {}",
            currentRow ? statementLocation(currentRow->offset) : std::string())});
    }

    label(done);
    return {u32(abi::sdt_bool), w.value("load i32, ptr " + okSlot + ", align 4")};
}

bool ScalarMethod::tryEmitWriteMemRecord(const std::vector<Argument> &args) {
    if (args.size() < 2 || args.size() > 3 || absentArgument(args[0]) || absentArgument(args[1]))
        return false;
    const auto peeked = peekVariableSlotType(args[0]);
    if (!peeked || !records.isNativeDllRecord(peeked->first))
        return false;
    auto slot = address(args[0]);
    auto dstAddr = cast(expr(args[1]), platformUInt);
    auto dstPtr = w.value("inttoptr " + string(scalarType(platformUInt)) + " " + dstAddr.ir + " to ptr");
    const bool hasCap = args.size() >= 3 && !absentArgument(args[2]);
    const string capIr = hasCap ? cast(expr(args[2]), abi::sdt_int).ir : string("-1");

    auto nonNull = w.value("icmp ne ptr " + dstPtr + ", null");
    string valid = nonNull;
    if (hasCap) {
        auto capUnlim = w.value("icmp eq i32 " + capIr + ", -1");
        auto capPos = w.value("icmp sgt i32 " + capIr + ", 0");
        auto capValid = w.value("or i1 " + capUnlim + ", " + capPos);
        valid = w.value("and i1 " + nonNull + ", " + capValid);
    }
    const string doWrite = fresh("wm_body"), done = fresh("wm_done");
    w.line("br i1 " + valid + ", label %" + doWrite + ", label %" + done);
    label(doWrite);

    records.require(slot.type);
    std::set<u32> parents;
    const auto lay = nativeDllLayout(slot.type, parents);
    if (!slot.isArray()) {
        auto managedObj = w.value("load ptr, ptr " + slot.ptr + ", align 1");
        auto objNonNull = w.value("icmp ne ptr " + managedObj + ", null");
        const string recLive = fresh("wm_rec_live");
        w.line("br i1 " + objNonNull + ", label %" + recLive + ", label %" + done);
        label(recLive);
        const string tmp = "%" + fresh("wm_rec_tmp");
        entry << "  " << tmp << " = alloca " << lay.llvmType
              << ", align " << (std::max)(4u, lay.align) << "\n";
        const string szStr = to_string(lay.byteSize);
        w.line("call void @llvm.memset.p0.i32(ptr " + tmp + ", i8 0, i32 " + szStr + ", i1 false)");
        string scratch;
        dllFields(slot.type, managedObj, tmp, /*unpack=*/false, scratch, handlerEnc);
        string copyBytes = szStr;
        if (hasCap) {
            auto capNeg = w.value("icmp slt i32 " + capIr + ", 0");
            auto capOver = w.value("icmp sgt i32 " + capIr + ", " + szStr);
            auto useFull = w.value("or i1 " + capNeg + ", " + capOver);
            copyBytes = w.value("select i1 " + useFull + ", i32 " + szStr + ", i32 " + capIr);
        }
        w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + dstPtr + ", ptr " + tmp + ", i32 " + copyBytes + ", i1 false)");
        if (!scratch.empty())
            w.line("call void @easy_free_dll_scratch(ptr " + scratch + ")");
        w.line("br label %" + done);
    } else {
        auto array = w.value("load ptr, ptr " + slot.ptr + ", align 1");
        auto count = w.value("call i32 @easy_array_length(ptr " + array + ")");
        auto hasElems = w.value("icmp sgt i32 " + count + ", 0");
        const string arrLive = fresh("wm_rarr_live");
        w.line("br i1 " + hasElems + ", label %" + arrLive + ", label %" + done);
        label(arrLive);
        auto rank = w.value("load i32, ptr " + array + ", align 1");
        auto hdr = w.value("add i32 " + rank + ", 1");
        auto elements = w.value("getelementptr i32, ptr " + array + ", i32 " + hdr);
        auto totalBytes = w.value("mul i32 " + count + ", " + to_string(lay.byteSize));
        auto tmpBuf = w.value("call ptr @krnl_MMalloc(i32 " + totalBytes + ")");
        w.line("call void @llvm.memset.p0.i32(ptr " + tmpBuf + ", i8 0, i32 " + totalBytes + ", i1 false)");
        string scratch;
        dllRecordArray(slot.type, elements, tmpBuf, count, /*unpack=*/false, scratch, handlerEnc);
        string copyBytes = totalBytes;
        if (hasCap) {
            auto capNeg = w.value("icmp slt i32 " + capIr + ", 0");
            auto capOver = w.value("icmp sgt i32 " + capIr + ", " + totalBytes);
            auto useFull = w.value("or i1 " + capNeg + ", " + capOver);
            copyBytes = w.value("select i1 " + useFull + ", i32 " + totalBytes + ", i32 " + capIr);
        }
        w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + dstPtr + ", ptr " + tmpBuf + ", i32 " + copyBytes + ", i1 false)");
        w.line("call void @krnl_MFree(ptr " + tmpBuf + ")");
        if (!scratch.empty())
            w.line("call void @easy_free_dll_scratch(ptr " + scratch + ")");
        w.line("br label %" + done);
    }

    label(done);
    return true;
}

string ScalarMethod::sourceArgumentWord(const Argument &arg) {
    if (arg.kind == Argument::Kind::Variable && arg.accessors.empty()) {
        auto it = locals.find(arg.id);
        if (it != locals.end() && it->second.type == abi::sdt_all && !it->second.isArray() && it->second.borrowed)
            return w.value("load i32, ptr " + it->second.ptr + ", align 1");
    }
    auto value = expr(arg);
    if (scalarType(value.type) == std::string_view("ptr"))
        return w.value("ptrtoint ptr " + value.ir + " to i32");
    return w.value("extractvalue %easy_any " + cast(value,abi::sdt_all).ir + ", 0");
}

ScalarValue ScalarMethod::userCall(u32 id, const std::vector<Argument> &arguments, const Argument *receiver, u16 flags) {
    const auto *calleeHandler = model.FindHandler(id);
    if (!calleeHandler) throw Incomplete{};
    if (target.supportsInlineX86Asm() && records.hasMachineCode(*calleeHandler))
        callsMachineCode = true;
    for (size_t i = calleeHandler->argumentVariables.size(); i < arguments.size(); ++i)
        if (!absentArgument(arguments[i])) throw Incomplete{};
    records.requireMethod(id);
    const bool classMethod = records.classes.Find(calleeHandler->assembly) && edk::ids::AssemblyKindOf(calleeHandler->assembly) == edk::ids::AssemblyKind::Class;
    const bool virtualCall = classMethod &&
                             (receiver || (!(flags & 0x10) && method.assembly == calleeHandler->assembly));
    const bool raw = !virtualCall && records.rawAnyParameters(*calleeHandler);
    const auto &formals = calleeHandler->argumentVariables;
    std::vector<string> values(formals.size());
    const size_t firstArgument = pendingArguments.size();
    for (size_t i = formals.size(); i-- > 0;) {
        const auto &param = formals[i];
        bool absent = i >= arguments.size() || absentArgument(arguments[i]);
        const bool indirect = indirectParam(param);
        if (absent && !(param.flags & 4) && !param.name.empty()) throw Incomplete{};
        size_t unitNext = 0;
        const auto *directUnit = !absent ? unitReference(arguments[i], unitNext) : nullptr;
        const bool isDirectUnitRef = directUnit && unitNext == arguments[i].accessors.size();
        std::optional<Local> reference;
        if (indirect && !absent && arguments[i].kind == Argument::Kind::Variable &&
            !units.contains(arguments[i].id) && !unitProperty(arguments[i]))
            reference = address(arguments[i]);
        const bool coercedReference = reference && param.type != abi::sdt_all &&
            reference->type != param.type && !records.derives(reference->type, param.type);
        if (reference && (reference->isArray() != bool(param.flags & 8) ||
                          (reference->isArray() && coercedReference)))
            throw Incomplete{};
        if (indirect && (!reference || coercedReference)) {
            // 原版 e.exe (0x433373–0x4333B6)：严格传址模式下允许把同类型资源常量（#常量）
            // 直接以静态持久槽地址传给“参考”形参（如 SetType(#文本常量) 后 _取指针文本）。
            const bool projectConstantByRef = !coercedReference && !absent && (param.flags & 2) &&
                !(param.flags & 8) && param.type != abi::sdt_all &&
                arguments[i].kind == Argument::Kind::Constant &&
                arguments[i].token == TokenByte(Token::ProjectConstant) &&
                arguments[i].accessors.empty();
            if (projectConstantByRef) {
                const auto actual = expr(arguments[i]);
                if (actual.type == param.type) {
                    const string slot = "@easy_const_byref_" + to_string(addressConstants.size());
                    addressConstants.push_back(slot + " = internal global " +
                                               string(scalarType(actual.type)) + " " + actual.ir + ", align 4\n");
                    values[i] = "ptr " + slot;
                    if (param.flags & 4) values[i] += ", i32 1";
                    continue;
                }
            }
            // 原版 e.exe 允许把窗口/窗口组件直接传给对应窗口组件类型的“参考”形参（底层以 8 字节句柄槽传递）。
            const bool windowUnitByRef = !coercedReference && isDirectUnitRef && (param.flags & 2) &&
                !(param.flags & 8) &&
                (param.type == directUnit->type ||
                 ((param.type == 0x10003 || isCoreMenu(param.type)) && windowUnitType(directUnit->type)) ||
                 param.type == abi::sdt_all);
            // 原版 e.exe 允许把字面量/右值传给非数组“通用型, 参考”形参（如 STDCALL_1_STR(fn, "ucrtbase.dll")、
            // 白银::取文本长度s("abc")），按实参类型物化临时槽并传槽地址；显式强类型“参考”形参仍执行 10165 检查。
            const bool anyScalarByRef = !coercedReference && !absent && (param.flags & 2) &&
                !(param.flags & 8) && param.type == abi::sdt_all;
            // 预编译 .ec 模块内部子程序（如精易模块 11.1.5 里的 文本_取随机字符 -> 取指针_文本型("0123456789")）
            // 已由模块作者编译完成，原版 e.exe 不会在宿主工程里对其二次套用宿主严格传址检查。
            const bool importedModuleHandler =
                input.importedHandlerModules && input.importedHandlerModules->contains(method.id);
            // A temporary has no caller variable to receive the callee's write-back.
            if ((param.flags & 2) && !absent && !windowUnitByRef && !anyScalarByRef &&
                !importedModuleHandler && input.settings.rawByRefPassing == 0) {
                const string paramLabel = param.name.empty()
                    ? std::format("第 {} 个参数", i + 1)
                    : std::format("第 {} 个参数“{}”", i + 1, param.name);
                throw std::runtime_error(std::format(
                    "错误(10165): 所指定参数需要以“参考”方式传递，但是此处无法将所提供参数的地址传递过去。"
                    "（调用 {} 的{}；若需兼容旧源码，可在编译选项中关闭“严格参数参考传递检查”或传入 --no-check-byref） {}",
                    calleeHandler->name.empty() ? std::format("0x{:08X}", calleeHandler->id) : calleeHandler->name,
                    paramLabel,
                    statementLocation(currentRow ? currentRow->offset : runtimeOffset)));
            }
            if (param.flags & 8) {
                auto tmp = arrayArgument(param.type,absent ? nullptr : &arguments[i]);
                pendingArguments.push_back({param.type, tmp, true});
                values[i] = "ptr " + tmp;
                if (param.flags & 4) values[i] += absent ? ", i32 0" : ", i32 1";
                continue;
            }
            auto tmp = "%" + fresh("arg_slot");
            ScalarValue actual{};
            if (coercedReference) {
                // A coercion passes a temporary slot, so the callee cannot write back.
                actual = {reference->type, w.value("load " + string(scalarType(reference->type)) +
                                                   ", ptr " + reference->ptr + ", align 1")};
            } else if (!absent) {
                actual = expr(arguments[i]);
            }
            const u32 type = param.type == abi::sdt_all && !absent ? actual.type : param.type;
            const u32 slotAlign = irBytes(scalarType(type)) >= 8 ? 8u : 4u;
            entry << "  " << tmp << " = alloca " << scalarType(type) << ", align " << slotAlign << "\n";
            if (absent && recordType(type)) {
                records.require(type);
                w.line("call void @" + recordOp("new", type) + "(ptr " + tmp + ")");
            } else {
                auto converted = absent ? ScalarValue{} : cast(actual, type);
                const bool canSteal = !absent && (recordType(type) || ownedType(type));
                const string value = absent ? "zeroinitializer"
                                            : (canSteal ? takeOrCopyValue(converted) : copyValue(converted));
                w.line("store " + string(scalarType(type)) + " " + value + ", ptr " + tmp + ", align 1");
            }
            if (recordType(type) || ownedType(type) || type == abi::sdt_all)
                pendingArguments.push_back({type, tmp, false});
            values[i] = "ptr " + tmp;
        } else if (raw && param.type == abi::sdt_all && !indirect) {
            if ((param.flags & 4) && !absent && records.rawAnyOptional8Byte(*calleeHandler)) {
                // Original e.exe passes 8-byte scalars (int64/uint64/double/DateTime) across
                // BOTH DWORD slots of an optional by-value 通用型 parameter in native-asm
                // helpers without 是否为空 (e.g. 取高位_8字节 / 取低位_8字节: [esp+4]=lo32,
                // [esp+8]=hi32, ret 8), while 4-byte/pointer/windowUnit/borrowed-any values
                // pass [word0, present=1].
                if (arguments[i].kind == Argument::Kind::Variable && arguments[i].accessors.empty()) {
                    auto it = locals.find(arguments[i].id);
                    if (it != locals.end() && it->second.type == abi::sdt_all && !it->second.isArray() && it->second.borrowed) {
                        const string word0 = w.value("load i32, ptr " + it->second.ptr + ", align 1");
                        values[i] = "i32 " + word0 + ", i32 1";
                        continue;
                    }
                }
                auto value = expr(arguments[i]);
                const bool is8Scalar =
                    value.type == abi::sdt_int64 || value.type == abi::sdt_uint64 ||
                    value.type == abi::sdt_double || value.type == abi::sdt_date_time;
                if (is8Scalar) {
                    const std::string_view ty = scalarType(value.type);
                    const string bits = (ty == "double")
                        ? w.value("bitcast double " + value.ir + " to i64") : value.ir;
                    const string lo = w.value("trunc i64 " + bits + " to i32");
                    const string shifted = w.value("lshr i64 " + bits + ", 32");
                    const string hi = w.value("trunc i64 " + shifted + " to i32");
                    values[i] = "i32 " + lo + ", i32 " + hi;
                    continue;
                }
                if (value.type == abi::sdt_all) {
                    const string lo = w.value("extractvalue %easy_any " + value.ir + ", 0");
                    const string hi = w.value("extractvalue %easy_any " + value.ir + ", 1");
                    const string tag = w.value("extractvalue %easy_any " + value.ir + ", 2");
                    const string isI64 = w.value("icmp eq i32 " + tag + ", " + to_string(static_cast<i32>(abi::sdt_int64)));
                    const string isU64 = w.value("icmp eq i32 " + tag + ", " + to_string(static_cast<i32>(abi::sdt_uint64)));
                    const string isDbl = w.value("icmp eq i32 " + tag + ", " + to_string(static_cast<i32>(abi::sdt_double)));
                    const string isDt  = w.value("icmp eq i32 " + tag + ", " + to_string(static_cast<i32>(abi::sdt_date_time)));
                    const string m1 = w.value("or i1 " + isI64 + ", " + isU64);
                    const string m2 = w.value("or i1 " + isDbl + ", " + isDt);
                    const string is8 = w.value("or i1 " + m1 + ", " + m2);
                    const string word1 = w.value("select i1 " + is8 + ", i32 " + hi + ", i32 1");
                    values[i] = "i32 " + lo + ", i32 " + word1;
                    continue;
                }
                const std::string_view ty = scalarType(value.type);
                const string word0 = (ty == "ptr")
                    ? w.value("ptrtoint ptr " + value.ir + " to i32")
                    : w.value("extractvalue %easy_any " + cast(value, abi::sdt_all).ir + ", 0");
                values[i] = "i32 " + word0 + ", i32 1";
                continue;
            }
            values[i] = "i32 " + (absent ? string("0") : sourceArgumentWord(arguments[i]));
        } else if (absent) {
            values[i] = string(indirect ? "ptr" : scalarType(param.type)) + " zeroinitializer";
        } else if (indirect) {
            values[i] = "ptr " + reference->ptr;
        } else {
            auto v = implicitIntegerCast(expr(arguments[i]),param.type,currentRow ? currentRow->offset : runtimeOffset);
            values[i] = string(scalarType(param.type)) + " " + v.ir;
        }
        if (param.flags & 4) values[i] += absent ? ", i32 0" : ", i32 1";
    }
    string args, callee = "@" + scalarName(id);
    if (classMethod) {
        Local slot{method.assembly, 0, "%self", true};
        if (receiver && receiver->kind == Argument::Kind::Call && receiver->accessors.empty()) {
            auto value = expr(*receiver);
            if (!recordType(value.type)) throw Incomplete{};
            auto tmp = "%" + fresh("receiver");
            entry << "  " << tmp << " = alloca ptr, align 4\n";
            w.line("store ptr " + value.ir + ", ptr " + tmp + ", align 1");
            slot = {value.type,0,tmp,true};
        } else if (receiver) slot = address(*receiver);
        if (!records.derives(slot.type, calleeHandler->assembly)) throw Incomplete{};
        args = "ptr " + slot.ptr;
        // NativeEmitInternalCall dispatches explicit receivers virtually, but calls an implicit base directly.
        if (virtualCall) {
            const auto targets = records.classes.VirtualTargets(slot.type, id);
            for (auto implementation : targets)
                records.requireMethod(implementation);
            const bool canDevirt = targets.size() == 1 &&
                !target.isDllLike() && !target.isStaticLib() && !target.isEpk() && !records.hostBoundary;
            const auto *soleImpl = canDevirt ? model.FindHandler(targets[0]) : nullptr;
            if (soleImpl && !records.rawAnyParameters(*soleImpl)) {
                callee = "@" + scalarName(targets[0]);
            } else {
                auto object = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                auto table = w.value("load ptr, ptr " + object + ", align 1");
                auto index = records.virtualSlot(calleeHandler->assembly, id);
                auto cell = w.value("getelementptr ptr, ptr " + table + ", i32 " + to_string(index));
                callee = w.value("load ptr, ptr " + cell + ", align 1");
            }
        }
    } else if (receiver) throw Incomplete{};
    for (const auto &v : values) args += (args.empty() ? "" : ", ") + v;
    const bool calleeAsync = !virtualCall && isAsyncHandler(*calleeHandler, input);
    const bool calleeFallible = !virtualCall && isFallibleHandler(*calleeHandler, input);
    string callErrSlot;
    if (!calleeAsync && calleeFallible) {
        const string ety = errorRecordTy();
        callErrSlot = "%" + fresh("call_err");
        entry << "  " << callErrSlot << " = alloca " << ety << ", align " << stackAlign() << "\n";
        w.line("store " + ety + " zeroinitializer, ptr " + callErrSlot + ", align 1");
        if (!args.empty()) args += ", ";
        args += "ptr " + callErrSlot;
    }
    const u32 effectiveRetType = calleeAsync ? u32(abi::sdt_int64) : calleeHandler->resultType;
    const string callRetTy = calleeAsync ? string("i64") : string(userReturnType(effectiveRetType));
    // x86 置入代码里的通用指针调用器（如 `leave; pop eax; xchg [esp], eax; jmp eax`）可能按目标真实
    // 实参个数 pop 栈，少于声明形参字节数；调用前后用内联汇编保存并复位 ESP，防止 LLVM -O2 删掉复位指令导致返回踩坏栈帧。
    const bool guardNativeSp = target.supportsInlineX86Asm() && !virtualCall &&
                               records.hasMachineCode(*calleeHandler);
    string savedSp;
    if (guardNativeSp)
        savedSp = w.value("call i32 asm sideeffect \"movl %esp, $0\", \"=r\"()");
    const char *callCc = virtualCall ? userCallingConvention() : records.handlerCallingConvention(*calleeHandler);
    const string decCallArgs = virtualCall ? args : records.decorateHandlerArgs(*calleeHandler, args);
    const string call = string("call ") + callCc + callRetTy + " " + callee + "(" + decCallArgs + ")";
    string result;
    if (effectiveRetType) {
        result = w.value(call);
        if (!calleeAsync && x86RegisterFloatReturn(effectiveRetType))
            result = w.value("bitcast " + callRetTy + " " + result + " to " + scalarType(effectiveRetType));
    } else {
        w.line(call);
    }
    captureSourceType();
    if (guardNativeSp)
        w.line("call void asm sideeffect \"movl $0, %esp\", \"r,~{memory}\"(i32 " + savedSp + ")");
    emitReleaseArguments(firstArgument);
    pendingArguments.resize(firstArgument);
    if (calleeAsync) {
        if (suppressAutoAwait) {
            return {abi::sdt_int64, result};
        }
        return awaitTaskHandle(result, calleeHandler->resultType, calleeFallible);
    }
    if (calleeFallible) {
        auto ecode = w.value("load i32, ptr " + callErrSlot + ", align 1");
        auto failed = w.value("icmp ne i32 " + ecode + ", 0");
        const auto lblErr = fresh("fallible_err");
        const auto lblOk = fresh("fallible_ok");
        w.line("br i1 " + failed + ", label %" + lblErr + ", label %" + lblOk);
        label(lblErr);
        emitPropagateOrCatchError(callErrSlot);
        label(lblOk);
    }
    if (effectiveRetType == abi::sdt_all) trackAnyTemporary(result);
    if (ownedType(effectiveRetType)) temporaries.push_back(result);
    if (recordType(effectiveRetType)) {
        records.require(effectiveRetType);
        auto tmp = "%" + fresh("returned_record");
        entry << "  " << tmp << " = alloca ptr, align 4\n";
        w.line("store ptr " + result + ", ptr " + tmp + ", align 1");
        recordTemporaries.push_back({effectiveRetType, tmp, result});
    }
    guardHostCall();
    return {effectiveRetType, result};
}

} // namespace easyc::codegen::llvm_ir::detail
