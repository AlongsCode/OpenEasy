#include "llvm/scalar_method.hpp"
#include <stdexcept>

namespace easyc::codegen::llvm_ir::detail {

// ScalarMethod slice: ownership move/copy/steal, assignment, exchange, returns, and choice.
bool ScalarMethod::tryStealTemporary(const ScalarValue &v) {
    if (v.type == abi::sdt_all) {
        for (auto it = anyTemporaries.rbegin(); it != anyTemporaries.rend(); ++it) {
            if (it->valueIr == v.ir) {
                anyTemporaries.erase(std::next(it).base());
                return true;
            }
        }
        return false;
    }
    if (recordType(v.type)) {
        for (auto it = recordTemporaries.rbegin(); it != recordTemporaries.rend(); ++it) {
            if (it->type == v.type && it->valueIr == v.ir) {
                recordTemporaries.erase(std::next(it).base());
                return true;
            }
        }
        return false;
    }
    if (ownedType(v.type)) {
        for (auto it = temporaries.rbegin(); it != temporaries.rend(); ++it) {
            if (*it == v.ir) {
                temporaries.erase(std::next(it).base());
                return true;
            }
        }
        return false;
    }
    return false;
}

string ScalarMethod::copyValue(const ScalarValue &v) {
    if (v.type == abi::sdt_all)
        return w.value("call %easy_any @easy_any_copy(%easy_any " + v.ir + ")");
    if (recordType(v.type)) {
        records.require(v.type);
        return w.value("call ptr @" + recordOp("copy", v.type) + "(ptr " + v.ir + ")");
    }
    if (!ownedType(v.type))
        return v.ir;
    if (v.type == abi::sdt_text && handlerEnc == edk::attrs::BoundaryEncoding::Utf16) {
        records.usedBoundaryEncoding = true;
        return w.value("call ptr @easy_boundary_copy_utf16(ptr " + v.ir + ")");
    }
    return w.value("call ptr @easy_copy(ptr " + v.ir + ", i1 " + (v.type == abi::sdt_bin ? "true)" : "false)"));
}

string ScalarMethod::takeOrCopyValue(const ScalarValue &v) {
    if (tryStealTemporary(v))
        return v.ir;
    return copyValue(v);
}

void ScalarMethod::exchange(const Argument &a, const Argument &b, bool force) {
    if (a.kind != Argument::Kind::Variable || b.kind != Argument::Kind::Variable || unitProperty(a) || unitProperty(b))
        throw std::runtime_error("错误(10156): \"交换变量\"命令只能接受变量参数。");
    auto left = address(a), right = address(b);
    if (left.type == abi::sdt_all || right.type == abi::sdt_all)
        throw std::runtime_error("错误(10156): \"交换变量\"命令只能接受变量参数。");
    if (!force && (left.type != right.type || left.isArray() != right.isArray()))
        throw std::runtime_error("错误(10157): \"交换变量\"命令的两个变量参数的数据类型必须完全一致。");
    const string lt = left.isArray() ? "ptr" : scalarType(left.type);
    const string rt = right.isArray() ? "ptr" : scalarType(right.type);
    auto isSmallSlot = [](const string &t) {
        return t == "i8" || t == "i16" || t == "i32" || t == "float";
    };
    if (force && lt != rt && isSmallSlot(lt) && isSmallSlot(rt)) {
        // 原版易语言中字节型/短整数型/整数型/小数型局部变量统一占 4 字节槽位，
        // 允许强制交换变量在 4 字节标量槽之间互换（通过安全零扩展/截断避免越界读写）。
        auto toI32 = [&](const string &ty, const string &val) -> string {
            if (ty == "i32") return val;
            if (ty == "float") return w.value("bitcast float " + val + " to i32");
            return w.value("zext " + ty + " " + val + " to i32");
        };
        auto fromI32 = [&](const string &ty, const string &val) -> string {
            if (ty == "i32") return val;
            if (ty == "float") return w.value("bitcast i32 " + val + " to float");
            return w.value("trunc i32 " + val + " to " + ty);
        };
        auto x = toI32(lt, w.value("load " + lt + ", ptr " + left.ptr + ", align 1"));
        auto y = toI32(rt, w.value("load " + rt + ", ptr " + right.ptr + ", align 1"));
        w.line("store " + lt + " " + fromI32(lt, y) + ", ptr " + left.ptr + ", align 1");
        w.line("store " + rt + " " + fromI32(rt, x) + ", ptr " + right.ptr + ", align 1");
        return;
    }
    const auto width = [&](const string &t) -> u32 {
        if (t == "ptr") return target.pointerBytes();
        return t == "i8" ? 1u : t == "i16" ? 2u : (t == "double" || t == "i64") ? 8u : 4u;
    };
    if (width(lt) != width(rt))
        throw std::runtime_error("错误(10159): \"交换变量\"命令的两个变量参数的数据尺寸不一致。");
    const string swapTy = (lt == "ptr" || rt == "ptr") ? "ptr" : lt;
    auto x = w.value("load " + swapTy + ", ptr " + left.ptr + ", align 1");
    auto y = w.value("load " + swapTy + ", ptr " + right.ptr + ", align 1");
    string leftTrk, leftTrkPtr, rightTrk, rightTrkPtr;
    if (left.boundaryTextParam && lt == "ptr") {
        leftTrkPtr = w.value("getelementptr ptr, ptr " + left.ptr + ", i32 1");
        leftTrk = w.value("load ptr, ptr " + leftTrkPtr + ", align 1");
    }
    if (right.boundaryTextParam && rt == "ptr") {
        rightTrkPtr = w.value("getelementptr ptr, ptr " + right.ptr + ", i32 1");
        rightTrk = w.value("load ptr, ptr " + rightTrkPtr + ", align 1");
    }
    w.line("store " + swapTy + " " + y + ", ptr " + left.ptr + ", align 1");
    w.line("store " + swapTy + " " + x + ", ptr " + right.ptr + ", align 1");
    if (!leftTrkPtr.empty()) {
        w.line("store ptr " + y + ", ptr " + leftTrkPtr + ", align 1");
        records.usedBoundaryEncoding = true;
        auto nn = w.value("icmp ne ptr " + leftTrk + ", null");
        auto nx = w.value("icmp ne ptr " + leftTrk + ", " + x);
        auto ny = w.value("icmp ne ptr " + leftTrk + ", " + y);
        auto need = w.value("and i1 " + w.value("and i1 " + nn + ", " + nx) + ", " + ny);
        const auto doFree = fresh("xchg_ftrk_l"), doneFree = fresh("xchg_ftrk_ld");
        w.line("br i1 " + need + ", label %" + doFree + ", label %" + doneFree);
        label(doFree);
        w.line("call void @easy_boundary_free_text(ptr " + leftTrk + ")");
        w.line("br label %" + doneFree);
        label(doneFree);
    }
    if (!rightTrkPtr.empty()) {
        w.line("store ptr " + x + ", ptr " + rightTrkPtr + ", align 1");
        records.usedBoundaryEncoding = true;
        auto nn = w.value("icmp ne ptr " + rightTrk + ", null");
        auto nx = w.value("icmp ne ptr " + rightTrk + ", " + x);
        auto ny = w.value("icmp ne ptr " + rightTrk + ", " + y);
        auto need = w.value("and i1 " + w.value("and i1 " + nn + ", " + nx) + ", " + ny);
        if (!leftTrkPtr.empty())
            need = w.value("and i1 " + need + ", " + w.value("icmp ne ptr " + rightTrk + ", " + leftTrk));
        const auto doFree = fresh("xchg_ftrk_r"), doneFree = fresh("xchg_ftrk_rd");
        w.line("br i1 " + need + ", label %" + doFree + ", label %" + doneFree);
        label(doFree);
        w.line("call void @easy_boundary_free_text(ptr " + rightTrk + ")");
        w.line("br label %" + doneFree);
        label(doneFree);
    }
}

void ScalarMethod::storeValue(const Local &dst, const ScalarValue &v, bool allowMove) {
    if (dst.type == abi::sdt_all)
        throw std::runtime_error("错误(10051): “赋值”库命令的参数“被赋值的变量或变量数组”需要直接提供数组或非数组变量。");
    if (ownedType(dst.type) && !dst.boundaryTextParam &&
        (handlerEnc == edk::attrs::BoundaryEncoding::Utf8 || dst.type == abi::sdt_bin)) {
        if (!allowMove || !tryStealTemporary(v)) {
            w.line("call void @easy_assign_copy(ptr " + dst.ptr + ", ptr " + v.ir + ", i1 " +
                   (dst.type == abi::sdt_bin ? "true)" : "false)"));
            return;
        }
        auto old = w.value("load ptr, ptr " + dst.ptr + ", align 1");
        w.line("call void @krnl_MFree(ptr " + old + ")");
        w.line("store ptr " + v.ir + ", ptr " + dst.ptr + ", align 1");
        return;
    }
    if (recordType(dst.type) && records.canAssignInPlace(dst.type)) {
        records.require(dst.type);
        if (!allowMove || !tryStealTemporary(v)) {
            w.line("call void @" + recordOp("assign", dst.type) + "(ptr " + dst.ptr + ", ptr " + v.ir + ")");
            return;
        }
        w.line("call void @" + recordOp("release", dst.type) + "(ptr " + dst.ptr + ")");
        w.line("store ptr " + v.ir + ", ptr " + dst.ptr + ", align 1");
        return;
    }
    const auto value = allowMove ? takeOrCopyValue(v) : copyValue(v);
    if (recordType(dst.type))
        w.line("call void @" + recordOp("release", dst.type) + "(ptr " + dst.ptr + ")");
    else if (ownedType(dst.type)) {
        auto old = w.value("load ptr, ptr " + dst.ptr + ", align 1");
        if (handlerEnc != edk::attrs::BoundaryEncoding::Utf8 && dst.type == abi::sdt_text) {
            records.usedBoundaryEncoding = true;
            if (dst.boundaryTextParam) {
                auto trkPtr = w.value("getelementptr ptr, ptr " + dst.ptr + ", i32 1");
                auto trk = w.value("load ptr, ptr " + trkPtr + ", align 1");
                w.line("call void @easy_boundary_free_text(ptr " + old + ")");
                auto nn = w.value("icmp ne ptr " + trk + ", null");
                auto diff = w.value("icmp ne ptr " + trk + ", " + old);
                auto need = w.value("and i1 " + nn + ", " + diff);
                const auto doFree = fresh("store_ftrk"), doneFree = fresh("store_ftrk_d");
                w.line("br i1 " + need + ", label %" + doFree + ", label %" + doneFree);
                label(doFree);
                w.line("call void @easy_boundary_free_text(ptr " + trk + ")");
                w.line("br label %" + doneFree);
                label(doneFree);
                w.line("store ptr " + value + ", ptr " + trkPtr + ", align 1");
            } else {
                w.line("call void @easy_boundary_free_text(ptr " + old + ")");
            }
        } else {
            w.line("call void @krnl_MFree(ptr " + old + ")");
        }
    }
    w.line("store " + string(scalarType(dst.type)) + " " + value + ", ptr " + dst.ptr + ", align 1");
}

void ScalarMethod::freeTemporaries() {
    emitReleaseTemps(temporaries, recordTemporaries, anyTemporaries);
    anyTemporaries.clear();
    recordTemporaries.clear();
    temporaries.clear();
}

void ScalarMethod::captureSourceType() {
    if (sourceVariant) {
        auto tag = w.value("call i32 asm sideeffect \"\", \"={ecx}\"()");
        w.line("store i32 " + tag + ", ptr %source_type, align 4");
    }
}

void ScalarMethod::emitReturn(string value, bool explicitValue) {
    if (isAsyncMethod) {
        const string retMData = "%" + fresh("coro_ret_mdata");
        entry << "  " << retMData << " = alloca %MDATA_INF, align " << stackAlign() << "\n";
        if (method.resultType) {
            storeScalarToMData(retMData, {method.resultType, value});
        } else {
            w.line("store %MDATA_INF zeroinitializer, ptr " + retMData + ", align 1");
        }
        (void)emitAsyncOpCall(2, {
            {abi::sdt_int64, "%__task_id", false},
            {0u, retMData, true},
        });
        if (explicitValue && method.resultType) {
            if (ownedType(method.resultType)) {
                w.line("call void @krnl_MFree(ptr " + value + ")");
            } else if (recordType(method.resultType)) {
                auto rslot = "%" + fresh("coro_ret_rec");
                entry << "  " << rslot << " = alloca ptr, align " << stackAlign() << "\n";
                w.line("store ptr " + value + ", ptr " + rslot + ", align 1");
                w.line("call void @" + recordOp("release", method.resultType) + "(ptr " + rslot + ")");
            } else if (method.resultType == abi::sdt_all) {
                auto aslot = "%" + fresh("coro_ret_any");
                entry << "  " << aslot << " = alloca %easy_any, align 4\n";
                w.line("store %easy_any " + value + ", ptr " + aslot + ", align 1");
                w.line("call void @easy_release_any(ptr " + aslot + ")");
            }
        }
    }
    if (trackEventReturn)
        w.line(string("store i32 ") + (explicitValue ? "1" : "0") + ", ptr %event_present, align 4");
    freeTemporaries();
    emitReleaseLocalsAndDirSearch();
    if (isAsyncMethod) {
        w.line("br label %__coro_cleanup");
        return;
    }
    if (!method.resultType) {
        w.line("ret void");
    } else if (x86RegisterFloatReturn(method.resultType)) {
        const string wire = userReturnType(method.resultType);
        const string bits = (value == "zeroinitializer")
            ? string("0")
            : w.value("bitcast " + string(scalarType(method.resultType)) + " " + value + " to " + wire);
        w.line("ret " + wire + " " + bits);
    } else {
        w.line("ret " + string(scalarType(method.resultType)) + " " + value);
    }
}

ScalarValue ScalarMethod::trackTemporary(ScalarValue value) {
    if (value.type == abi::sdt_all)
        trackAnyTemporary(value.ir);
    else if (ownedType(value.type))
        temporaries.push_back(value.ir);
    else if (recordType(value.type)) {
        auto slot = "%" + fresh("owned_object");
        entry << "  " << slot << " = alloca ptr, align 4\n";
        w.line("store ptr " + value.ir + ", ptr " + slot + ", align 1");
        recordTemporaries.push_back({value.type, slot, value.ir});
    }
    return value;
}

ScalarValue ScalarMethod::captureOwnedValue(ScalarValue value) {
    value.ir = takeOrCopyValue(value);
    return trackTemporary(std::move(value));
}

ScalarValue ScalarMethod::prepareChoiceCall(const Argument &call) {
    const auto first = preparedChoiceCalls.size();
    if (call.library == eobjparse::program::CallLibrary::kUserSubprogram ||
        call.library == eobjparse::program::CallLibrary::kDllCommand) {
        for (const auto &arg : call.args) {
            if (arg.kind == Argument::Kind::Call && !absentArgument(arg)) {
                auto value = prepareChoiceCall(arg);
                preparedChoiceCalls.push_back({&arg, std::move(value)});
            }
        }
    }
    auto value = expr(call);
    preparedChoiceCalls.resize(first);
    return captureOwnedValue(std::move(value));
}

ScalarValue ScalarMethod::choice(std::span<const Argument> args, ChoiceMode mode) {
    const bool indexed = mode == ChoiceMode::IndexedBranch || mode == ChoiceMode::LegacyIndexed;
    const bool executeBranch = mode == ChoiceMode::IndexedBranch;
    const auto choiceOffset = runtimeOffset;
    if (args.size() < 2 || (!indexed && args.size() != 3)) throw Incomplete{};
    const auto &selector = args.front();
    std::optional<int> constantIndex;
    if (indexed) {
        constantIndex = executeBranch ? semantics::FoldInt32(selector, "仅执行分支", &input)
                                      : consoleInteger(selector);
        if (constantIndex && (*constantIndex <= 0 || size_t(*constantIndex) >= args.size()))
            throw std::runtime_error(std::format("错误(10085): “{}”命令的索引值小于 1 或超出分支数 {}",
                                                  executeBranch ? "仅执行分支" : "多项选择", statementLocation(choiceOffset)));
    }
    // 原版先求值参数中的调用，再读取条件或索引并选择返回值。
    std::vector<std::optional<ScalarValue>> prepared;
    if (mode == ChoiceMode::LegacyBoolean || mode == ChoiceMode::LegacyIndexed) {
        prepared.resize(args.size());
        for (size_t i = 0; i < args.size(); ++i)
            if (args[i].kind == Argument::Kind::Call && !absentArgument(args[i]))
                prepared[i] = prepareChoiceCall(args[i]);
    }
    const auto operand = [&](size_t i) {
        return !prepared.empty() && prepared[i] ? *prepared[i] : expr(args[i]);
    };
    if (constantIndex)
        return operand(static_cast<size_t>(*constantIndex));
    if (!indexed && selector.kind == Argument::Kind::Boolean)
        return operand(selector.number ? 1 : 2);
    struct Arm {
        string start, finish;
        ScalarValue value;
        std::vector<string> temps;
        std::vector<RecordTemporary> records;
        std::vector<AnyTemporary> anys;
    };
    std::vector<Arm> arms(args.size() - 1);
    for (auto &arm : arms) {
        arm.start = fresh("choice_arm");
        arm.finish = fresh("choice_value");
    }
    if (indexed) {
        auto idx = cast(operand(0), abi::sdt_int);
        auto invalid = fresh("choice_range");
        w.line("switch i32 " + idx.ir + ", label %" + invalid + " [");
        for (size_t i = 0; i < arms.size(); ++i)
            w.line("  i32 " + to_string(i + 1) + ", label %" + arms[i].start);
        w.line("]");
        label(invalid);
        constexpr int kLegacyChoiceInvalidIndex = 9;
        constexpr int kExecuteBranchInvalidIndex = 12;
        reportRuntimeError(executeBranch ? kExecuteBranchInvalidIndex : kLegacyChoiceInvalidIndex, choiceOffset);
    } else {
        const auto pred = !prepared.empty() && prepared.front()
            ? w.value("icmp ne i32 " + cast(*prepared.front(), abi::sdt_bool).ir + ", 0")
            : condition(selector);
        w.line("br i1 " + pred + ", label %" + arms[0].start + ", label %" + arms[1].start);
    }
    pushTemporaryFrame();
    std::set<u32> types;
    for (size_t i = 0; i < arms.size(); ++i) {
        auto &arm = arms[i];
        label(arm.start);
        arm.value = operand(i + 1);
        arm.temps.swap(temporaries);
        arm.records.swap(recordTemporaries);
        arm.anys.swap(anyTemporaries);
        types.insert(arm.value.type);
        w.line("br label %" + arm.finish);
    }
    bool any = types.erase(u32(abi::sdt_all)) != 0;
    u32 common = types.empty() ? u32(abi::sdt_all) : *types.begin();
    if (types.size() > 1) {
        if (!std::ranges::all_of(types, numericType))
            throw std::runtime_error(executeBranch
                ? "错误(10084): “仅执行分支”的各分支返回类型必须相同或可以互相转换。"
                : "错误(10084): “选择”和“多项选择”命令的各备选参数数据类型必须相同或可以互相转换。");
        common = types.contains(abi::sdt_float) || types.contains(abi::sdt_double) ? u32(abi::sdt_double) :
                 types.contains(abi::sdt_int64) ? u32(abi::sdt_int64) : u32(abi::sdt_int);
    }
    if (any && numericType(common)) common = abi::sdt_double;
    auto done = fresh("choice_end");
    string inputs;
    for (auto &arm : arms) {
        label(arm.finish);
        temporaries.swap(arm.temps);
        recordTemporaries.swap(arm.records);
        anyTemporaries.swap(arm.anys);
        auto v = cast(arm.value, common);
        auto result = takeOrCopyValue(v);
        freeTemporaries();
        if (!inputs.empty()) inputs += ", ";
        inputs += "[ " + result + ", %" + block + " ]";
        w.line("br label %" + done);
    }
    label(done);
    auto value = w.value("phi " + string(scalarType(common)) + " " + inputs);
    popTemporaryFrame();
    return trackTemporary({common, std::move(value)});
}

} // namespace easyc::codegen::llvm_ir::detail
