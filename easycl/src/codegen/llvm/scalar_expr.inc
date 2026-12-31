// ScalarMethod slice: ownership move/copy/steal, returns, choice, expression
// evaluation, arithmetic, text, comparison, and boolean conditions.
    bool tryStealTemporary(const ScalarValue &v) {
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
    string copyValue(const ScalarValue &v) {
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
    string takeOrCopyValue(const ScalarValue &v) {
        if (tryStealTemporary(v))
            return v.ir;
        return copyValue(v);
    }
    void raiseIf(const string &failed, u32 exception) {
        const auto bad = fresh("exception"), done = fresh("ok");
        w.line("br i1 " + failed + ", label %" + bad + ", label %" + done);
        label(bad);
        if (records.hostBoundary) reportRuntimeError(exception, runtimeOffset);
        else {
            w.line("call x86_stdcallcc void @RaiseException(i32 " + to_string(exception) + ", i32 1, i32 0, ptr null)");
            w.line("unreachable");
        }
        label(done);
    }
    void exchange(const Argument &a, const Argument &b, bool force) {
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
    void storeValue(const Local &dst, const ScalarValue &v, bool allowMove = true) {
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
    void freeTemporaries() {
        emitReleaseTemps(temporaries, recordTemporaries, anyTemporaries);
        anyTemporaries.clear();
        recordTemporaries.clear();
        temporaries.clear();
    }
    void captureSourceType() {
        if (sourceVariant) {
            auto tag = w.value("call i32 asm sideeffect \"\", \"={ecx}\"()");
            w.line("store i32 " + tag + ", ptr %source_type, align 4");
        }
    }
    void emitReturn(string value, bool explicitValue = false) {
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
    enum class ChoiceMode { BooleanBranch, IndexedBranch, LegacyBoolean, LegacyIndexed };

    ScalarValue trackTemporary(ScalarValue value) {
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

    ScalarValue captureOwnedValue(ScalarValue value) {
        value.ir = takeOrCopyValue(value);
        return trackTemporary(std::move(value));
    }
    ScalarValue prepareChoiceCall(const Argument &call) {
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

    ScalarValue choice(std::span<const Argument> args, ChoiceMode mode) {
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
            if (!std::ranges::all_of(types,numericType))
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
    ScalarValue expr(const Argument &a, u32 intHint = 0u) {
        const auto prepared = std::ranges::find(preparedChoiceCalls, &a, &PreparedChoiceCall::argument);
        if (prepared != preparedChoiceCalls.end())
            return prepared->value;
        if (a.kind == Argument::Kind::Call) runtimeOffset = a.callOffset;
        if (auto p = unitProperty(a)) return readProperty(*p);
        size_t next = 0;
        if (const auto *unit = unitReference(a,next); unit && next == a.accessors.size())
            return {unit->type,to_string((u64(unit->unit) << 32) | unit->form)};
        if (auto split = splitJsonSubscript(a))
            return jsonChainRead(a, *split);
        if (a.kind == Argument::Kind::Variable || (a.kind == Argument::Kind::Call && !a.accessors.empty())) {
            auto v = address(a);
            if (v.isArray() || (v.type == abi::sdt_all && v.borrowed)) throw Incomplete{};
            return {v.type, w.value("load " + string(scalarType(v.type)) + ", ptr " + v.ptr + ", align 1")};
        }
        if (!a.accessors.empty() || a.receiver.size() > 1 || (!a.receiver.empty() && a.library >= libraries.size() && a.library != 0xfffe))
            throw Incomplete{};
        if (a.token == static_cast<u8>(Token::ArrayLiteralBegin)) {
            if (a.owner != 0u && a.owner != abi::sdt_byte)
                throw CompilationError({std::format(
                    "错误(10044): 不能将“{} 数组”数据转换到标量数据。 {}",
                    program::BuiltinTypeName(a.owner),
                    currentRow ? statementLocation(currentRow->offset) : std::string())});
            string bytes;
            for (const auto &item : a.args) {
                auto n = consoleInteger(item);
                if (!n) throw Incomplete{};
                bytes += static_cast<char>(static_cast<u8>(*n));
            }
            const auto id = literals.size();
            literals.emplace_back(abi::sdt_bin, std::move(bytes));
            return {static_cast<u32>(abi::sdt_bin), "@easy_literal_" + to_string(id)};
        }
        if (a.kind == Argument::Kind::Text || a.kind == Argument::Kind::ByteSet) {
            const bool binary = a.kind == Argument::Kind::ByteSet;
            if (!binary && handlerEnc != edk::attrs::BoundaryEncoding::Utf8)
                return emitEncodedTextLiteral(a.text, handlerEnc);
            const u32 type = binary ? abi::sdt_bin : abi::sdt_text;
            const auto id = literals.size();
            literals.emplace_back(type, binary ? a.text : text::EncodeFromUtf8(a.text, input.runtimeCharset));
            return {type, "@easy_literal_" + to_string(id)};
        }
        if (a.kind == Argument::Kind::Constant) {
            if (a.token == static_cast<u8>(Token::SubprogramAddress)) {
                records.requireMethod(a.id);
                if (const auto *callee = model.FindHandler(a.id)) {
                    const auto *owner = model.FindAssembly(callee->assembly);
                    const bool plainTextSub = owner && !owner->IsClass() &&
                        !isAsyncHandler(*callee, input) && !isFallibleHandler(*callee, input) &&
                        std::ranges::any_of(callee->argumentVariables, [](const auto &p) {
                            return p.type == abi::sdt_text && !(p.flags & (2 | 8));
                        });
                    if (plainTextSub) {
                        records.subptrThunks.insert(a.id);
                        return {static_cast<u32>(abi::sdt_sub_ptr), std::format("@easy_subptr_{:08X}", a.id)};
                    }
                }
                return {static_cast<u32>(abi::sdt_sub_ptr), "@" + scalarName(a.id)};
            }
            if (a.token == TokenByte(Token::ProjectConstant) && input.resource) {
                auto &constants = input.resource->constants;
                auto it = std::ranges::find(constants,a.id,&eobjparse::sections::ResourceConstant::id);
                if (it != constants.end() && it->kind != edk::ids::ResourceKind::Constant) {
                    auto bytes = sourceBytes(a);
                    const auto id = literals.size();
                    literals.emplace_back(abi::sdt_bin,string(bytes.begin(),bytes.end()));
                    return {u32(abi::sdt_bin),"@easy_literal_" + to_string(id)};
                }
                if (it != constants.end()) {
                    if (it->decodedValue.kind == eobjparse::sections::ConstantValue::Kind::UInt64) {
                        const auto n = it->decodedValue.uint64Value;
                        return {program::WideLiteralType(n), to_string(n)};
                    }
                    ByteReader reader(it->rawValue);
                    u8 tag = 0;
                    if (reader.U8(tag)) {
                        Argument literal;
                        u16 logical = 0;
                        if (tag == TokenByte(Token::BooleanLiteral) && reader.U16(logical) && reader.AtEnd()) {
                            literal.kind = Argument::Kind::Boolean;
                            literal.number = logical != 0;
                            return expr(literal);
                        }
                        if (tag == TokenByte(Token::DateTimeLiteral) && reader.F64(literal.number) && reader.AtEnd()) {
                            literal.kind = Argument::Kind::DateTime;
                            return expr(literal);
                        }
                    }
                }
            }
            auto value = semantics::FoldConstant(a, method.name, 0, &input);
            if (!value) throw Incomplete{};
            Argument literal;
            if (value->kind == semantics::Constant::Kind::Text) {
                literal.kind = Argument::Kind::Text;
                literal.text = value->text;
            } else if (value->kind == semantics::Constant::Kind::Number) {
                literal.kind = Argument::Kind::Number;
                literal.number = value->number;
            } else throw Incomplete{};
            return expr(literal);
        }
        if (a.token == TokenByte(Token::SdkTypeElement)) {
            const auto *desc = sdkTypeInfo(a.owner);
            if (!desc || !desc->m_pElementBegin || !a.id || a.id > u32(desc->m_nElementCount))
                throw Incomplete{};
            return {u32(abi::sdt_int), to_string(desc->m_pElementBegin[a.id - 1].m_nDefault)};
        }
        if (a.kind == Argument::Kind::UInt64) {
            if (a.owner == abi::sdt_int64)
                return {static_cast<u32>(abi::sdt_int64), to_string(std::bit_cast<i64>(a.integer))};
            return {a.owner ? a.owner : program::WideLiteralType(a.integer), to_string(a.integer)};
        }
        if (a.kind == Argument::Kind::Boolean)
            return {static_cast<u32>(abi::sdt_bool), a.number ? "1" : "0"};
        if (a.kind == Argument::Kind::Number && a.owner == abi::sdt_float) {
            const double exactFloat = static_cast<double>(static_cast<float>(a.number));
            return {static_cast<u32>(abi::sdt_float), std::format("0x{:016X}", std::bit_cast<uint64_t>(exactFloat))};
        }
        if (a.kind == Argument::Kind::Number && a.owner == abi::sdt_double)
            return {static_cast<u32>(abi::sdt_double), std::format("0x{:016X}", std::bit_cast<uint64_t>(a.number))};
        if (auto i = consoleInteger(a))
            return {static_cast<u32>(abi::sdt_int), to_string(*i)};
        if (a.kind == Argument::Kind::Number || a.kind == Argument::Kind::DateTime)
            return {u32(a.kind == Argument::Kind::DateTime ? abi::sdt_date_time : abi::sdt_double), std::format("0x{:016X}", std::bit_cast<uint64_t>(a.number))};
        if (a.kind != Argument::Kind::Call)
            throw Incomplete{};
        if (isStandardTypeSize(a.library, a.command) && a.receiver.empty())
            return standardTypeSize(a.args);
        if (keyword(a, ReservedCode::ReadMem) && a.receiver.empty())
            return readMemIntrinsic(a.args);
        if (keyword(a, ReservedCode::CallSubprogram) && a.receiver.empty())
            return callSubprogram(a.args);
        if (isSubprogramAddress(a.library, a.command) && a.receiver.empty())
            return subprogramAddress(a.args);
        if (const auto data = pointerCommand(a.library, a.command); data && a.receiver.empty())
            return pointerIntrinsic(a.args, *data);
        if (!a.receiver.empty() && a.library < libraries.size())
            return sdk(a.library,a.command,a.args,{},&a.receiver.front());
        if (a.library == 0xfffd)
            return dllCall(a.command, a.args);
        if (a.library == 0xfffe)
            return userCall(a.command, a.args, a.receiver.empty() ? nullptr : &a.receiver.front(),a.callFlags);
        if (!command::FindBuiltinCommand(a.library, a.command)) {
            if (a.library == 0 && a.receiver.empty() && a.args.size() >= 2) {
                const u16 res = coreReserved(a.command);
                if (res == 33770u || res == 33771u)
                    return emitDivMod(a.command, a.args, res == 33771u);
                if (a.command == 581u && tryEmitWriteMemRecord(a.args))
                    return {0u, {}};
            }
            return sdk(a.library, a.command, a.args);
        }
        if (keyword(a, ReservedCode::ClassSelf) && a.args.empty()) {
            if (!model.FindAssembly(method.assembly)->IsClass()) throw Incomplete{};
            // The language exposes the address from the hidden first argument as an integer.
            return {u32(abi::sdt_int),w.value("ptrtoint ptr %self to i32")};
        }
        if (keyword(a, ReservedCode::Macro)) {
            std::string plugin = !a.args.empty() && a.args.front().kind == Argument::Kind::Text
                                     ? std::string(a.args.front().text.c_str())
                                     : std::string();
            throw CompilationError({std::format(
                "错误(10161): 无法载入宏命令中所指定名称“{}”的编译器插件。 {}",
                plugin, currentRow ? statementLocation(currentRow->offset) : std::string())});
        }
        if (keyword(a, ReservedCode::FindFile)) return findFile(a.args);
        if (keyword(a, ReservedCode::DeleteMember)) return deleteMembers(a.args);
        if (keyword(a, ReservedCode::ArrayCount) && a.args.size() == 1) {
            auto slot = address(a.args.front());
            if (!slot.isArray()) throw Incomplete{};
            auto array = w.value("load ptr, ptr " + slot.ptr + ", align 1");
            auto size = w.value("call i32 @easy_array_length(ptr " + array + ")");
            return {static_cast<u32>(abi::sdt_int), size};
        }
        if (keyword(a, ReservedCode::ArrayBound) && a.args.size() == 2) {
            const auto &dimension = a.args[1];
            auto index = dimension.kind == Argument::Kind::Empty ? string("1") : cast(expr(dimension),abi::sdt_int).ir;
            auto slot = address(a.args[0]);
            if (!slot.isArray()) return {u32(abi::sdt_int), "0"};
            auto array = w.value("load ptr, ptr " + slot.ptr + ", align 1");
            return {u32(abi::sdt_int), w.value("call i32 @easy_array_bound(ptr " + array + ", i32 " + index + ")")};
        }
        if (keyword(a, ReservedCode::IsMissing) && a.args.size() == 1) {
            const auto &arg = a.args.front();
            auto param = std::ranges::find(method.argumentVariables, arg.id, &program::Variable::id);
            if (arg.kind != Argument::Kind::Variable || !arg.accessors.empty() ||
                param == method.argumentVariables.end() || !(param->flags & 4)) throw Incomplete{};
            auto missing = w.value("icmp eq i32 %present" + to_string(arg.id) + ", 0");
            return {static_cast<u32>(abi::sdt_bool), w.value("zext i1 " + missing + " to i32")};
        }
        if (keyword(a, ReservedCode::And) || keyword(a, ReservedCode::Or) || isComparison(a))
            return {static_cast<u32>(abi::sdt_bool), w.value("zext i1 " + condition(a) + " to i32")};
        if (keyword(a, ReservedCode::Not) && a.args.size() == 1) {
            auto negated = w.value("xor i1 " + condition(a.args.front()) + ", true");
            return {static_cast<u32>(abi::sdt_bool), w.value("zext i1 " + negated + " to i32")};
        }
        if (keyword(a, ReservedCode::Select))
            return choice(a.args, ChoiceMode::LegacyBoolean);
        if (keyword(a, ReservedCode::Choose))
            return choice(a.args, ChoiceMode::LegacyIndexed);
        if (keyword(a, ReservedCode::ExecuteBranch))
            return choice(a.args, ChoiceMode::IndexedBranch);
        if (keyword(a, ReservedCode::Await))
            return awaitExpr(a.args);
        if (keyword(a, ReservedCode::AsyncSpawn))
            return asyncSpawnExpr(a.args);
        if (keyword(a, ReservedCode::AwaitAll))
            return awaitAllExpr(a.args);
        if (keyword(a, ReservedCode::Negate) && a.args.size() == 1) {
            if (negativeWideLiteral(a))
                return {u32(abi::sdt_int64), "-" + to_string(a.args.front().integer)};
            auto value = cast(expr(a.args.front()), abi::sdt_double);
            return {u32(abi::sdt_double), w.value("fneg double " + value.ir)};
        }
        const bool mul = keyword(a, ReservedCode::Multiply);
        const bool sub = keyword(a, ReservedCode::Subtract);
        const bool div = keyword(a, ReservedCode::Divide);
        if (a.args.size() < 2 || !(mul || sub || div || keyword(a, ReservedCode::Add)))
            throw Incomplete{};
        const u32 childHint = (!div && (intHint == abi::sdt_int || intHint == abi::sdt_short ||
                                        intHint == abi::sdt_byte || intHint == abi::sdt_int64))
                                  ? intHint
                                  : 0u;
        auto lhs = expr(a.args[0], childHint);
        for (size_t i = 1; i < a.args.size(); ++i)
            lhs = arithmetic(lhs, expr(a.args[i], childHint), mul, sub, div,
                             i == 1 && consoleInteger(a.args[0]).has_value() ? consoleInteger(a.args[0]) : std::nullopt,
                             consoleInteger(a.args[i]), childHint);
        return lhs;
    }
    ScalarValue callCoreDoubleVarargs(u32 cmd, std::span<const ScalarValue> vals) {
        if (cmd >= static_cast<u32>(lib.m_nCmdCount)) throw Incomplete{};
        const char *symbol = nullptr;
        if (!isDynamicLink()) {
            if (!symbols[0]) throw Incomplete{};
            symbol = symbols[0][cmd];
            if (reinterpret_cast<uintptr_t>(symbol) < 0x10000 || !*symbol) throw Incomplete{};
        }
        const size_t count = vals.size();
        auto buf = "%" + fresh("args"), ret = "%" + fresh("result");
        entry << "  " << buf << " = alloca [" << count << " x %MDATA_INF], align " << stackAlign() << "\n"
              << "  " << ret << " = alloca %MDATA_INF, align " << stackAlign() << "\n";
        w.line("store %MDATA_INF zeroinitializer, ptr " + ret + ", align 1");
        for (size_t i = 0; i < count; ++i) {
            auto p = w.value("getelementptr %MDATA_INF, ptr " + buf + ", i32 " + to_string(i));
            w.line("store %MDATA_INF zeroinitializer, ptr " + p + ", align 1");
            auto d = cast(vals[i], abi::sdt_double);
            w.line("store double " + d.ir + ", ptr " + p + ", align 1");
            auto tag = w.value("getelementptr %MDATA_INF, ptr " + p + ", i32 0, i32 1");
            w.line("store i32 " + to_string(static_cast<int>(abi::sdt_double)) + ", ptr " + tag + ", align 1");
        }
        usedCommands.emplace(0, cmd);
        if (isDynamicLink()) {
            w.line(std::format("call void @easy_dyn_call_lib_cmd(i32 0, i32 {}, ptr {}, i32 {}, ptr {})",
                               cmd, ret, count, buf));
        } else {
            const string name = "\"" + llvmBytes(symbol) + "\"";
            commands.insert(name);
            w.line("call void @" + name + "(ptr " + ret + ", i32 " + to_string(count) + ", ptr " + buf + ")");
        }
        captureSourceType();
        return {static_cast<u32>(abi::sdt_double), w.value("load double, ptr " + ret + ", align 1")};
    }
    ScalarValue emitDivMod(u32 cmd, const std::vector<Argument> &args, bool isMod) {
        if (args.size() < 2)
            return sdk(0, cmd, args);
        for (const auto &arg : args)
            if (absentArgument(arg))
                return sdk(0, cmd, args);
        // The original compiler evaluates calls in source order, then reads
        // variable operands. Keep the operands in their original arithmetic order.
        std::vector<ScalarValue> vals(args.size());
        for (size_t i = 0; i < args.size(); ++i)
            if (args[i].kind == Argument::Kind::Call) vals[i] = expr(args[i]);
        for (size_t i = args.size(); i-- > 0;)
            if (args[i].kind != Argument::Kind::Call) vals[i] = expr(args[i]);

        bool hasFloat = false;
        bool hasSigned = false;
        bool hasU32 = false;
        bool hasI64 = false;
        bool hasU64 = false;
        bool hasPlatformInt = false;
        bool hasPlatformUInt = false;
        bool hasExplicitI64 = false;
        bool hasExplicitU64 = false;
        for (const auto &v : vals) {
            if (v.type == abi::sdt_float || v.type == abi::sdt_double) {
                hasFloat = true;
                continue;
            }
            const auto r = integerRange(v.type);
            if (!r.bits)
                return callCoreDoubleVarargs(cmd, vals);
            if (!r.isUnsigned) hasSigned = true;
            if (r.bits == 32 && r.isUnsigned) hasU32 = true;
            if (r.bits == 64 && !r.isUnsigned) hasI64 = true;
            if (r.bits == 64 && r.isUnsigned) hasU64 = true;
            if (v.type == platformInt) hasPlatformInt = true;
            if (v.type == platformUInt) hasPlatformUInt = true;
            if (v.type == abi::sdt_int64) hasExplicitI64 = true;
            if (v.type == abi::sdt_uint64) hasExplicitU64 = true;
        }

        // A host may return from report_error. In that case the whole variadic
        // command returns zero immediately, even when more divisors follow.
        string done, zeroInputs;
        const auto checkDivisor = [&](u32 type, const string &acc, const string &rhs) {
            const bool fp = type == abi::sdt_double;
            const string zero = fp ? "0.0" : "0";
            if (done.empty()) done = fresh("divmod_done");
            const auto bad = fresh("divmod_zero"), ok = fresh("divmod_ok");
            auto isZero = w.value(string(fp ? "fcmp oeq " : "icmp eq ") + scalarType(type) + " " + rhs + ", " + zero);
            w.line("br i1 " + isZero + ", label %" + bad + ", label %" + ok);
            label(bad);
            ScalarValue fallbackArgs[2] = {{type, acc}, {type, rhs}};
            (void)callCoreDoubleVarargs(cmd, fallbackArgs);
            zeroInputs += "[ " + zero + ", %" + block + " ], ";
            w.line("br label %" + done);
            label(ok);
        };
        const auto finish = [&](u32 type, const string &acc) -> ScalarValue {
            if (done.empty()) return {type, acc};
            const string last = block;
            w.line("br label %" + done);
            label(done);
            return {type, w.value("phi " + string(scalarType(type)) + " " + zeroInputs + "[ " + acc + ", %" + last + " ]")};
        };

        // Floating-point operands (float / double): inline IEEE-754 fdiv+trunc / frem with exact zero-divisor fallback.
        if (hasFloat) {
            string acc = cast(vals[0], abi::sdt_double).ir;
            for (size_t i = 1; i < vals.size(); ++i) {
                string rhs = cast(vals[i], abi::sdt_double).ir;
                checkDivisor(abi::sdt_double, acc, rhs);
                if (isMod) {
                    acc = w.value("frem double " + acc + ", " + rhs);
                } else {
                    auto raw = binary64(w.value("fdiv double " + acc + ", " + rhs));
                    auto absVal = w.value("call double @llvm.fabs.f64(double " + raw + ")");
                    // Any finite IEEE-754 double with |x| >= 2^52 is already an exact integer;
                    // clamping out-of-range inputs to 0.0 keeps fptosi poison-free and branchless.
                    auto small = w.value("fcmp olt double " + absVal + ", 0x4330000000000000");
                    auto safe = w.value("select i1 " + small + ", double " + raw + ", double 0.0");
                    auto ti = w.value("fptosi double " + safe + " to i64");
                    auto td = w.value("sitofp i64 " + ti + " to double");
                    auto truncated = w.value("call double @llvm.copysign.f64(double " + td + ", double " + raw + ")");
                    acc = w.value("select i1 " + small + ", double " + truncated + ", double " + raw);
                }
            }
            return finish(abi::sdt_double, acc);
        }

        // All-integer operands: C++-style usual arithmetic promotions.
        // - Narrow signed/unsigned fitting in i32 -> signed i32
        // - Unsigned <= 32-bit with u32 -> unsigned u32
        // - Mixed signed + u32, or signed i64 -> signed i64 (avoids negative-to-unsigned wrap)
        // - Any u64 -> unsigned u64 (matching arithmetic())
        u32 commonType = abi::sdt_int;
        bool isUnsigned = false;
        unsigned bits = 32;
        if (hasU64) {
            commonType = (target.is64Bit() && hasPlatformUInt && !hasExplicitU64) ? platformUInt : u32(abi::sdt_uint64);
            isUnsigned = true;
            bits = 64;
        } else if (hasI64 || (hasU32 && hasSigned)) {
            commonType = (target.is64Bit() && hasPlatformInt && !hasExplicitI64) ? platformInt : u32(abi::sdt_int64);
            isUnsigned = false;
            bits = 64;
        } else if (hasU32) {
            commonType = (!target.is64Bit() && hasPlatformUInt) ? platformUInt : u32(abi::sdt_uint32);
            isUnsigned = true;
            bits = 32;
        } else {
            commonType = (!target.is64Bit() && hasPlatformInt) ? platformInt : u32(abi::sdt_int);
            isUnsigned = false;
            bits = 32;
        }

        const string irTy = bits == 64 ? "i64" : "i32";
        const string op = isUnsigned ? (isMod ? "urem " : "udiv ") : (isMod ? "srem " : "sdiv ");
        const string minVal = bits == 64 ? "-9223372036854775808" : "-2147483648";

        string acc = cast(vals[0], commonType).ir;
        for (size_t i = 1; i < vals.size(); ++i) {
            string rhs = cast(vals[i], commonType).ir;
            const auto constRhs = consoleInteger(args[i]);
            if (constRhs && (isUnsigned ? (*constRhs > 0) : (*constRhs != 0))) {
                const string divisor = to_string(*constRhs);
                if (!isUnsigned && *constRhs == -1) {
                    if (isMod) {
                        acc = "0";
                    } else {
                        auto isMin = w.value("icmp eq " + irTy + " " + acc + ", " + minVal);
                        auto safeDiv = w.value("select i1 " + isMin + ", " + irTy + " 1, " + irTy + " -1");
                        acc = w.value("sdiv " + irTy + " " + acc + ", " + safeDiv);
                    }
                } else {
                    acc = w.value(op + irTy + " " + acc + ", " + divisor);
                }
                continue;
            }
            checkDivisor(commonType, acc, rhs);
            if (isUnsigned) {
                acc = w.value(op + irTy + " " + acc + ", " + rhs);
            } else {
                // Identical overflow guard for sdiv and srem enables LLVM GVN + x86 divrem fusion.
                auto isMin = w.value("icmp eq " + irTy + " " + acc + ", " + minVal);
                auto isM1 = w.value("icmp eq " + irTy + " " + rhs + ", -1");
                auto isOvf = w.value("and i1 " + isMin + ", " + isM1);
                auto safeRhs = w.value("select i1 " + isOvf + ", " + irTy + " 1, " + irTy + " " + rhs);
                acc = w.value(op + irTy + " " + acc + ", " + safeRhs);
            }
        }
        return finish(commonType, acc);
    }
    ScalarValue arithmetic(ScalarValue lhs, ScalarValue rhs, bool mul, bool sub, bool div,
                           std::optional<int> leftLiteral, std::optional<int> rightLiteral,
                           u32 intHint = 0u) {
        if (!mul && !sub && !div) {
            if (lhs.type == abi::sdt_all && ownedType(rhs.type)) lhs = cast(lhs,rhs.type);
            if (rhs.type == abi::sdt_all && ownedType(lhs.type)) rhs = cast(rhs,lhs.type);
        }

        const auto isUnsigned = [](u32 type) { return type == platformUInt || type == abi::sdt_uint32 || type == abi::sdt_uint64 || type == abi::sdt_uint16; };
        if ((isUnsigned(lhs.type) || isUnsigned(rhs.type)) && string(scalarType(lhs.type)).starts_with("i") &&
            string(scalarType(rhs.type)).starts_with("i")) {
            const bool wide = string(scalarType(lhs.type)) == "i64" || string(scalarType(rhs.type)) == "i64";
            const u32 type = lhs.type == platformUInt || rhs.type == platformUInt ?
                (wide && !target.is64Bit() ? abi::sdt_uint64 : platformUInt) : wide ? abi::sdt_uint64 : abi::sdt_uint32;
            lhs = cast(lhs, type);
            rhs = cast(rhs, type);
            if (div) {
                auto zero = w.value("icmp eq " + string(scalarType(type)) + " " + rhs.ir + ", 0");
                raiseIf(zero,0xc0000094u); // The Win32 DIV instruction faults on zero; LLVM udiv alone would yield poison.
            }
            return {type, w.value(string(div ? "udiv " : mul ? "mul " : sub ? "sub " : "add ") +
                                  scalarType(type) + " " + lhs.ir + ", " + rhs.ir)};
        }
        if ((lhs.type == platformInt || rhs.type == platformInt) && numericType(lhs.type) &&
            numericType(rhs.type) && string(scalarType(lhs.type)).starts_with("i") &&
            string(scalarType(rhs.type)).starts_with("i")) {
            const u32 type = !target.is64Bit() && (lhs.type == abi::sdt_int64 || rhs.type == abi::sdt_int64) ? u32(abi::sdt_int64) : platformInt;
            const string ir = scalarType(type);
            lhs = cast(lhs, type);
            rhs = cast(rhs, type);
            if (div) {
                raiseIf(w.value("icmp eq " + ir + " " + rhs.ir + ", 0"),0xc0000094u);
                auto min = w.value("icmp eq " + ir + " " + lhs.ir + ", " + (ir == "i64" ? "-9223372036854775808" : "-2147483648"));
                auto minusOne = w.value("icmp eq " + ir + " " + rhs.ir + ", -1");
                raiseIf(w.value("and i1 " + min + ", " + minusOne),0xc0000095u);
            }
            return {type, w.value(string(div ? "sdiv " : mul ? "mul " : sub ? "sub " : "add ") +
                                  ir + " " + lhs.ir + ", " + rhs.ir)};
        }
        if (!mul && !sub && !div && isSignedLongAddition(lhs.type, rhs.type)) {
            lhs = cast(lhs, abi::sdt_int64);
            rhs = cast(rhs, abi::sdt_int64);
            return {static_cast<u32>(abi::sdt_int64), w.value("add i64 " + lhs.ir + ", " + rhs.ir)};
        }
        if (!sub && !div && !mul && lhs.type == abi::sdt_bin && rhs.type == abi::sdt_bin) {
            auto ptr = w.value("call ptr @easy_concat_binary(ptr " + lhs.ir + ", ptr " + rhs.ir + ")");
            temporaries.push_back(ptr);
            return {u32(abi::sdt_bin), ptr};
        }
        if (!sub && !div && !mul && lhs.type == abi::sdt_text && rhs.type == abi::sdt_text) {
            auto left = nonnullText(lhs.ir), right = nonnullText(rhs.ir);
            auto ptr = w.value("call ptr @easy_concat_text(ptr " + left + ", ptr " + right + ")");
            temporaries.push_back(ptr);
            return {static_cast<u32>(abi::sdt_text), ptr};
        }
        auto fitsSignedI32 = [](u32 t) {
            return t == abi::sdt_int || t == abi::sdt_short || t == abi::sdt_byte || t == abi::sdt_uint16;
        };
        const bool ints = fitsSignedI32(lhs.type) && fitsSignedI32(rhs.type);
        auto small = [](std::optional<int> n) {
            return n && *n >= -(1 << 22) && *n <= (1 << 22);
        };
        // 当结果直接落入整数目标（如 b = b + 1 或 和 = 和 + 字节集[j]）且两侧均可无损提升为 32 位有符号整数时，
        // 走原生整数算术（i32 / i64），避免退化为 double + volatile 舍入 + fptosi。
        if (ints && !div) {
            if (intHint == abi::sdt_int || intHint == abi::sdt_short || intHint == abi::sdt_byte) {
                auto l32 = cast(lhs, abi::sdt_int);
                auto r32 = cast(rhs, abi::sdt_int);
                return {u32(abi::sdt_int),
                        w.value(string(mul ? "mul i32 " : sub ? "sub i32 " : "add i32 ") + l32.ir + ", " + r32.ir)};
            }
            if (intHint == abi::sdt_int64 && (!mul || small(leftLiteral) || small(rightLiteral))) {
                auto l64 = cast(lhs, abi::sdt_int64);
                auto r64 = cast(rhs, abi::sdt_int64);
                return {u32(abi::sdt_int64),
                        w.value(string(mul ? "mul i64 " : sub ? "sub i64 " : "add i64 ") + l64.ir + ", " + r64.ir)};
            }
        }
        lhs = cast(lhs, abi::sdt_double);
        rhs = cast(rhs, abi::sdt_double);
        auto value = w.value(string(div ? "fdiv" : mul ? "fmul" : sub ? "fsub" : "fadd") + " double " + lhs.ir + ", " + rhs.ir);
        if (!ints || (mul && !small(leftLiteral) && !small(rightLiteral)))
            value = binary64(value);
        return {static_cast<u32>(abi::sdt_double), value, ints && !div};
    }
    string nonnullText(const string &text) {
        auto empty = w.value("icmp eq ptr " + text + ", null");
        return w.value("select i1 " + empty + ", ptr @easy_empty_text, ptr " + text);
    }
    bool isComparison(const Argument &a) const {
        const u16 r = a.library == 0 ? coreReserved(a.command) : 0;
        return a.kind == Argument::Kind::Call && a.library == 0 &&
               r >= static_cast<u16>(ReservedCode::Equal) &&
               r <= static_cast<u16>(ReservedCode::GreaterEqual);
    }
    string condition(const Argument &a) {
        if (a.kind == Argument::Kind::Call) runtimeOffset = a.callOffset;
        if (keyword(a, ReservedCode::And) || keyword(a, ReservedCode::Or)) {
            if (a.args.empty()) throw Incomplete{};
            const bool all = keyword(a, ReservedCode::And);
            auto done = fresh("logical_end");
            string inputs;
            for (size_t i = 0; i < a.args.size(); ++i) {
                pushTemporaryFrame();
                auto pred = condition(a.args[i]);
                freeTemporaries();
                popTemporaryFrame();
                const bool last = i + 1 == a.args.size();
                if (!inputs.empty()) inputs += ", ";
                inputs += "[ " + (last ? pred : all ? string("false") : string("true")) + ", %" + block + " ]";
                if (last) w.line("br label %" + done);
                else {
                    auto next = fresh("operand");
                    w.line("br i1 " + pred + ", label %" + (all ? next : done) + ", label %" + (all ? done : next));
                    label(next);
                }
            }
            label(done);
            return w.value("phi i1 " + inputs);
        }
        if (!isComparison(a)) {
            auto value = expr(a);
            value = cast(value,abi::sdt_bool);
            return w.value("icmp ne i32 " + value.ir + ", 0");
        }
        if (a.args.size() != 2 || !a.accessors.empty() || !a.receiver.empty()) throw Incomplete{};
        const auto op = static_cast<ReservedCode>(coreReserved(a.command));
        auto l = expr(a.args[0]);
        auto r = expr(a.args[1]);
        const auto leftRange = integerRange(l.type), rightRange = integerRange(r.type);
        if (leftRange.bits && rightRange.bits && leftRange.isUnsigned != rightRange.isUnsigned) {
            const auto &signedSide = leftRange.isUnsigned ? r : l;
            const auto unsignedRange = leftRange.isUnsigned ? leftRange : rightRange;
            const bool fixedUnsigned = l.type == abi::sdt_uint16 || r.type == abi::sdt_uint16 ||
                l.type == abi::sdt_uint32 || r.type == abi::sdt_uint32 ||
                l.type == abi::sdt_uint64 || r.type == abi::sdt_uint64 || l.type == platformUInt || r.type == platformUInt;
            if (fixedUnsigned && !fitsIntegerLiteral(signedSide.ir,unsignedRange))
                integerWarning(l.type,r.type,a.callOffset,"有符号和无符号整数比较可能改变负数的比较结果，涉及");
        }
        if ((l.type == abi::sdt_all) != (r.type == abi::sdt_all)) {
            const auto concrete = l.type == abi::sdt_all ? r.type : l.type;
            const auto type = (ownedType(concrete) || concrete == abi::sdt_bool || concrete == abi::sdt_date_time ||
                               concrete == abi::sdt_sub_ptr || windowUnitType(concrete)) ? concrete : u32(abi::sdt_double);
            l = cast(l,type);
            r = cast(r,type);
        }
        if (windowUnitType(l.type) && windowUnitType(r.type) &&
            (op == ReservedCode::Equal || op == ReservedCode::NotEqual))
            return w.value(string(op == ReservedCode::Equal ? "icmp eq i64 " : "icmp ne i64 ") + l.ir + ", " + r.ir);
        if (l.type == abi::sdt_bool && r.type == abi::sdt_bool &&
            (op == ReservedCode::Equal || op == ReservedCode::NotEqual)) {
            auto left = w.value("icmp ne i32 " + l.ir + ", 0");
            auto right = w.value("icmp ne i32 " + r.ir + ", 0");
            return w.value(string(op == ReservedCode::Equal ? "icmp eq i1 " : "icmp ne i1 ") + left + ", " + right);
        }
        if (l.type == abi::sdt_bin && r.type == abi::sdt_bin &&
            (op == ReservedCode::Equal || op == ReservedCode::NotEqual)) {
            auto equal = w.value("call i1 @easy_binary_equal(ptr " + l.ir + ", ptr " + r.ir + ")");
            return op == ReservedCode::Equal ? equal : w.value("xor i1 " + equal + ", true");
        }
        if (l.type == abi::sdt_text && r.type == abi::sdt_text) {
            records.usedTextCompare = true;
            auto cmp = w.value("call i32 @easy_text_compare(ptr " + nonnullText(l.ir) + ", ptr " + nonnullText(r.ir) + ")");
            const char *pred[] = {"eq", "ne", "slt", "sgt", "sle", "sge"};
            return w.value(string("icmp ") + pred[static_cast<u16>(op) - static_cast<u16>(ReservedCode::Equal)] +
                           " i32 " + cmp + ", 0");
        }
        const bool unsignedInts = l.type == abi::sdt_uint32 || r.type == abi::sdt_uint32 ||
                                  l.type == abi::sdt_uint64 || r.type == abi::sdt_uint64 ||
                                  l.type == platformUInt || r.type == platformUInt ||
                                  l.type == abi::sdt_uint16 || r.type == abi::sdt_uint16;
        if (unsignedInts && string(scalarType(l.type)).starts_with("i") && string(scalarType(r.type)).starts_with("i")) {
            const bool wide = string(scalarType(l.type)) == "i64" || string(scalarType(r.type)) == "i64";
            const u32 type = wide ? abi::sdt_uint64 : abi::sdt_uint32;
            l = cast(l, type); r = cast(r, type);
            const char *pred[] = {"eq", "ne", "ult", "ugt", "ule", "uge"};
            return w.value(string("icmp ") + pred[static_cast<u16>(op) - static_cast<u16>(ReservedCode::Equal)] +
                           " " + scalarType(type) + " " + l.ir + ", " + r.ir);
        }
        if ((l.type == platformInt || r.type == platformInt) && numericType(l.type) && numericType(r.type) &&
            string(scalarType(l.type)).starts_with("i") && string(scalarType(r.type)).starts_with("i")) {
            const u32 type = string(scalarType(l.type)) == "i64" || string(scalarType(r.type)) == "i64" ? u32(abi::sdt_int64) : u32(abi::sdt_int);
            l = cast(l, type); r = cast(r, type);
            const char *pred[] = {"eq", "ne", "slt", "sgt", "sle", "sge"};
            return w.value(string("icmp ") + pred[static_cast<u16>(op) - static_cast<u16>(ReservedCode::Equal)] +
                           " " + scalarType(type) + " " + l.ir + ", " + r.ir);
        }
        if (l.type == abi::sdt_int && r.type == abi::sdt_int) {
            const char *pred[] = {"eq", "ne", "slt", "sgt", "sle", "sge"};
            return w.value(string("icmp ") + pred[static_cast<u16>(op) - static_cast<u16>(ReservedCode::Equal)] +
                           " i32 " + l.ir + ", " + r.ir);
        }
        l = cast(l, abi::sdt_double);
        r = cast(r, abi::sdt_double);
        auto delta = w.value("fsub double " + l.ir + ", " + r.ir);
        const string epsilon = "0x3E7AD7F29ABCAF48", negative = "0xBE7AD7F29ABCAF48";
        switch (op) {
        case ReservedCode::Equal:
        case ReservedCode::NotEqual:
            delta = w.value("call double @llvm.fabs.f64(double " + delta + ")");
            return w.value(string(op == ReservedCode::Equal ? "fcmp ult" : "fcmp oge") + " double " + delta + ", " + epsilon);
        case ReservedCode::Less: return w.value("fcmp ult double " + delta + ", " + negative);
        case ReservedCode::LessEqual: return w.value("fcmp ule double " + delta + ", " + epsilon);
        case ReservedCode::Greater: return w.value("fcmp ogt double " + delta + ", " + epsilon);
        default: return w.value("fcmp oge double " + delta + ", " + negative);
        }
    }
