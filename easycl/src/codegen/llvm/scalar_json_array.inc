// ScalarMethod slice: JSON struct/chain read & write, l-value addressing,
// and array operations & intrinsics.
    ScalarValue jsonStructCall(u32 command, const std::vector<Argument> &args, const Argument *receiver) {
        if (!receiver || args.size() != 1) throw Incomplete{};
        if (lib.m_nCmdCount <= static_cast<int>(kJsonToStructDescCmd))
            throw std::runtime_error("当前核心支持库版本过低，缺少 JSON 结构体编解码命令（需要新版 ERT）。");
        const bool isToStruct = (command == kJsonToStructCmd);
        u32 structType = 0;
        string structPtr;
        if (isToStruct) {
            auto slot = address(args[0]);
            if (slot.isArray() || edk::ids::KindByte(slot.type) != 0x41u)
                throw std::runtime_error("JSON.到结构 的参数必须是自定义数据类型变量。");
            structType = slot.type;
            structPtr = w.value("load ptr, ptr " + slot.ptr + ", align 1");
        } else {
            auto v = expr(args[0]);
            if (edk::ids::KindByte(v.type) != 0x41u)
                throw std::runtime_error("JSON.从结构 的参数必须是自定义数据类型。");
            structType = v.type;
            structPtr = v.ir;
        }
        const string descGlobal = records.requireStructDesc(structType);
        records.require(abi::kJsonDataType);
        const u32 targetCmd = isToStruct ? kJsonToStructDescCmd : kJsonFromStructDescCmd;

        const char *symbol = nullptr;
        if (!isDynamicLink()) {
            if (!symbols[0])
                throw std::runtime_error("错误：核心支持库未提供用于静态链接的静态库");
            symbol = symbols[0][targetCmd];
            if (reinterpret_cast<uintptr_t>(symbol) < 0x10000 || !*symbol)
                throw std::runtime_error(std::format("错误：核心支持库未提供命令 0x{:X} 的静态链接符号", targetCmd));
        }

        const string buf = "%" + fresh("jstruct_args"), ret = "%" + fresh("jstruct_ret");
        entry << "  " << buf << " = alloca [3 x %MDATA_INF], align " << stackAlign() << "\n"
              << "  " << ret << " = alloca %MDATA_INF, align " << stackAlign() << "\n";
        w.line("store %MDATA_INF zeroinitializer, ptr " + ret + ", align 1");

        // arg[0]: JSON receiver
        {
            auto rslot = address(*receiver);
            if (rslot.type != abi::kJsonDataType) throw Incomplete{};
            auto robj = w.value("load ptr, ptr " + rslot.ptr + ", align 1");
            w.line("store %MDATA_INF zeroinitializer, ptr " + buf + ", align 1");
            w.line("store ptr " + robj + ", ptr " + buf + ", align 1");
            auto tag = w.value("getelementptr %MDATA_INF, ptr " + buf + ", i32 0, i32 1");
            w.line("store i32 " + to_string(rslot.type) + ", ptr " + tag + ", align 1");
        }
        // arg[1]: EasyStructDesc* , arg[2]: struct_ptr
        const char *ptrIntTy = target.is64Bit() ? "i64" : "i32";
        const u32 ptrTag = target.is64Bit() ? abi::sdt_uint64 : abi::sdt_uint32;
        auto storePtrArg = [&](int idx, const string &ptrVal) {
            auto p = w.value("getelementptr %MDATA_INF, ptr " + buf + ", i32 " + to_string(idx));
            w.line("store %MDATA_INF zeroinitializer, ptr " + p + ", align 1");
            auto iv = w.value("ptrtoint ptr " + ptrVal + " to " + ptrIntTy);
            w.line("store " + string(ptrIntTy) + " " + iv + ", ptr " + p + ", align 1");
            auto tag = w.value("getelementptr %MDATA_INF, ptr " + p + ", i32 0, i32 1");
            w.line("store i32 " + to_string(static_cast<int>(ptrTag)) + ", ptr " + tag + ", align 1");
        };
        storePtrArg(1, descGlobal);
        storePtrArg(2, structPtr);

        usedCommands.emplace(0u, targetCmd);
        if (isDynamicLink()) {
            w.line(std::format("call void @easy_dyn_call_lib_cmd(i32 0, i32 {}, ptr {}, i32 3, ptr {})",
                               targetCmd, ret, buf));
        } else {
            const string name = "\"" + llvmBytes(symbol) + "\"";
            commands.insert(name);
            w.line("call void @" + name + "(ptr " + ret + ", i32 3, ptr " + buf + ")");
        }
        guardHostCall();
        return {abi::sdt_bool, w.value("load i32, ptr " + ret + ", align 1")};
    }

    std::optional<size_t> splitJsonSubscript(const Argument &a) {
        if (a.accessors.empty()) return std::nullopt;
        u32 type = 0;
        bool array = false;
        size_t dims = 0;
        if (a.kind == Argument::Kind::Variable) {
            size_t unitNext = 0;
            if (unitReference(a, unitNext)) return std::nullopt;
            const auto &scope = locals.contains(a.id) ? locals : globals;
            if (auto it = scope.find(a.id); it != scope.end()) {
                type = it->second.type;
                array = it->second.isArray();
                dims = it->second.shape.size();
            } else if (edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class) {
                if (records.isSelf(a.id, method)) {
                    type = method.assembly;
                } else {
                    const auto &fields = records.layout(method.assembly).fields;
                    auto fit = std::ranges::find(fields, a.id, &program::Variable::id);
                    if (fit == fields.end()) return std::nullopt;
                    type = fit->type;
                    dims = fit->arrayBounds.size();
                    array = !fit->arrayBounds.empty();
                }
            } else {
                return std::nullopt;
            }
        } else if (a.kind == Argument::Kind::Call) {
            if (a.library == 0xFFFEu) {
                const auto *callee = model.FindHandler(a.command);
                if (!callee) return std::nullopt;
                type = callee->resultType;
            } else if (a.library < libraries.size() && libraries[a.library] &&
                       a.command < static_cast<u32>(libraries[a.library]->m_nCmdCount)) {
                const auto &ci = libraries[a.library]->m_pBeginCmdInfo[a.command];
                type = sdkQualified(ci.m_dtRetValType, a.library);
                array = ci.returns_array();
                dims = array ? 1u : 0u;
            } else {
                return std::nullopt;
            }
        } else {
            return std::nullopt;
        }
        for (size_t i = 0; i < a.accessors.size();) {
            const auto &acc = a.accessors[i];
            if (acc.kind == Argument::Kind::Index) {
                if (!array && type == abi::kJsonDataType) {
                    for (size_t k = i; k < a.accessors.size(); ++k) {
                        if (a.accessors[k].kind != Argument::Kind::Index || a.accessors[k].args.size() != 1)
                            return std::nullopt;
                    }
                    return i;
                }
                if (array && type == abi::kJsonDataType && dims > 0) {
                    size_t consumed = 0;
                    while (i < a.accessors.size() && a.accessors[i].kind == Argument::Kind::Index && consumed < dims) {
                        ++i;
                        ++consumed;
                    }
                    array = false;
                    dims = 0;
                    continue;
                }
                while (i < a.accessors.size() && a.accessors[i].kind == Argument::Kind::Index) ++i;
                if (!array) return std::nullopt;
                array = false;
                dims = 0;
            } else if (acc.kind == Argument::Kind::Member) {
                if (array || !recordType(type)) return std::nullopt;
                const auto &fields = records.layout(type).fields;
                auto it = std::ranges::find(fields, acc.id, &program::Variable::id);
                if (it == fields.end() && input.savedNames) {
                    const auto &names = input.savedNames->savedNames;
                    auto saved = std::ranges::find(names, acc.id, &eobjparse::sections::SavedNameEntry::id);
                    if (saved != names.end() && !saved->name.empty()) {
                        it = std::ranges::find(fields, saved->name, &program::Variable::name);
                    }
                }
                if (it == fields.end()) return std::nullopt;
                type = it->type;
                dims = it->arrayBounds.size();
                array = !it->arrayBounds.empty();
                ++i;
            } else {
                return std::nullopt;
            }
        }
        return std::nullopt;
    }

    ScalarValue jsonChainRead(const Argument &a, size_t prefixCount) {
        if (lib.m_nCmdCount <= static_cast<int>(kJsonSetChainCmd))
            throw std::runtime_error("当前核心支持库版本过低，缺少 JSON 下标运行时命令（需要新版 ERT）。");
        records.require(abi::kJsonDataType);
        Argument rootArg = a;
        rootArg.accessors.resize(prefixCount);
        std::vector<Argument> callArgs;
        callArgs.reserve(a.accessors.size() - prefixCount);
        for (size_t k = prefixCount; k < a.accessors.size(); ++k)
            callArgs.push_back(a.accessors[k].args.front());
        return sdk(0, kJsonGetChainCmd, callArgs, std::nullopt, &rootArg);
    }

    void jsonChainWrite(const Argument &left, size_t prefixCount, const Argument &rhs) {
        if (lib.m_nCmdCount <= static_cast<int>(kJsonSetChainCmd))
            throw std::runtime_error("当前核心支持库版本过低，缺少 JSON 下标运行时命令（需要新版 ERT）。");
        records.require(abi::kJsonDataType);
        Argument rootArg = left;
        rootArg.accessors.resize(prefixCount);
        std::vector<Argument> callArgs;
        callArgs.reserve(1 + left.accessors.size() - prefixCount);
        callArgs.push_back(rhs);
        for (size_t k = prefixCount; k < left.accessors.size(); ++k)
            callArgs.push_back(left.accessors[k].args.front());
        sdk(0, kJsonSetChainCmd, callArgs, std::nullopt, &rootArg);
    }

    void jsonChainWriteScalar(const Argument &left, size_t prefixCount, const ScalarValue &rhs) {
        if (lib.m_nCmdCount <= static_cast<int>(kJsonSetChainCmd))
            throw std::runtime_error("当前核心支持库版本过低，缺少 JSON 下标运行时命令（需要新版 ERT）。");
        records.require(abi::kJsonDataType);
        Argument rootArg = left;
        rootArg.accessors.resize(prefixCount);
        const size_t numKeys = left.accessors.size() - prefixCount;
        const size_t count = 2 + numKeys;
        const string buf = "%" + fresh("jset_args"), ret = "%" + fresh("jset_ret");
        entry << "  " << buf << " = alloca [" << count << " x %MDATA_INF], align " << stackAlign() << "\n"
              << "  " << ret << " = alloca %MDATA_INF, align " << stackAlign() << "\n";
        w.line("store %MDATA_INF zeroinitializer, ptr " + ret + ", align 1");
        auto storeScalarArg = [&](size_t idx, ScalarValue v) {
            auto p = w.value("getelementptr %MDATA_INF, ptr " + buf + ", i32 " + to_string(idx));
            w.line("store %MDATA_INF zeroinitializer, ptr " + p + ", align 1");
            if (v.type == abi::sdt_all) {
                w.line("call void @easy_store_any(ptr " + p + ", %easy_any " + v.ir + ")");
                return;
            }
            if (ownedType(v.type)) {
                auto empty = w.value("icmp eq ptr " + v.ir + ", null");
                v.ir = w.value("select i1 " + empty + ", ptr " +
                               (v.type == abi::sdt_text ? "@easy_empty_text" : "@easy_empty_binary") + ", ptr " + v.ir);
            }
            w.line("store " + string(scalarType(v.type)) + " " + v.ir + ", ptr " + p + ", align 1");
            u32 t = v.type;
            if (t == platformInt) t = target.is64Bit() ? abi::sdt_int64 : abi::sdt_int;
            else if (t == platformUInt) t = target.is64Bit() ? abi::sdt_uint64 : abi::sdt_uint32;
            auto tag = w.value("getelementptr %MDATA_INF, ptr " + p + ", i32 0, i32 1");
            w.line("store i32 " + to_string(static_cast<int>(t)) + ", ptr " + tag + ", align 1");
        };
        for (size_t k = numKeys; k-- > 0;)
            storeScalarArg(2 + k, expr(left.accessors[prefixCount + k].args.front()));
        storeScalarArg(1, rhs);
        auto slot = address(rootArg);
        if (slot.type != abi::kJsonDataType || slot.isArray()) throw Incomplete{};
        w.line("store %MDATA_INF zeroinitializer, ptr " + buf + ", align 1");
        auto obj = w.value("load ptr, ptr " + slot.ptr + ", align 1");
        w.line("store ptr " + obj + ", ptr " + buf + ", align 1");
        auto rtag = w.value("getelementptr %MDATA_INF, ptr " + buf + ", i32 0, i32 1");
        w.line("store i32 " + to_string(static_cast<int>(abi::kJsonDataType)) + ", ptr " + rtag + ", align 1");
        usedCommands.emplace(0u, kJsonSetChainCmd);
        if (isDynamicLink()) {
            w.line(std::format("call void @easy_dyn_call_lib_cmd(i32 0, i32 {}, ptr {}, i32 {}, ptr {})",
                               kJsonSetChainCmd, ret, count, buf));
        } else {
            const char *sym = symbols[0] ? symbols[0][kJsonSetChainCmd] : nullptr;
            if (!sym || !*sym) throw Incomplete{};
            const string name = "\"" + llvmBytes(sym) + "\"";
            commands.insert(name);
            w.line("call void @" + name + "(ptr " + ret + ", i32 " + to_string(count) + ", ptr " + buf + ")");
        }
        guardHostCall();
    }

    Local address(const Argument &a) {
        if (auto split = splitJsonSubscript(a)) {
            auto val = jsonChainRead(a, *split);
            auto unboxed = unbox(val, abi::kJsonDataType);
            auto tmp = "%" + fresh("json_sub");
            entry << "  " << tmp << " = alloca ptr, align " << stackAlign() << "\n";
            w.line("store ptr " + unboxed.ir + ", ptr " + tmp + ", align 1");
            return {abi::kJsonDataType, 0, tmp, true};
        }
        if (a.kind == Argument::Kind::Call) {
            auto source = a;
            source.accessors.clear();
            auto value = expr(source);
            if (!recordType(value.type) && value.type != abi::sdt_bin) throw Incomplete{};
            auto tmp = "%" + fresh("result_slot");
            entry << "  " << tmp << " = alloca ptr, align " << stackAlign() << "\n";
            w.line("store ptr " + value.ir + ", ptr " + tmp + ", align 1");
            return accessChain({value.type,0,tmp,true},a.accessors);
        }
        if (a.kind != Argument::Kind::Variable) throw Incomplete{};
        return accessChain(variableRoot(a),a.accessors);
    }
    Local variableRoot(const Argument &a) {
        const auto &scope = locals.contains(a.id) ? locals : globals;
        if (auto it = scope.find(a.id); it != scope.end()) return it->second;
        Local self{method.assembly, 0, "%self", true};
        return records.isSelf(a.id,method) ? self : memberAddress(self,a.id);
    }
    Local accessChain(Local slot, std::span<const Argument> chain) {
        for (size_t i = 0; i < chain.size();) {
            const auto &access = chain[i];
            if (access.kind == Argument::Kind::Member) {
                slot = memberAddress(slot, access.id);
                ++i;
            } else if (access.kind == Argument::Kind::Index) {
                auto first = i++;
                while (i < chain.size() && chain[i].kind == Argument::Kind::Index) ++i;
                auto indices = chain.subspan(first,i-first);
                if (slot.isArray()) slot = arrayAddress(slot,indices);
                else if (slot.type == abi::sdt_bin && indices.size() == 1 && access.args.size() == 1) {
                    auto bin = w.value("load ptr, ptr " + slot.ptr + ", align 1");
                    bin = w.value("call ptr @easy_binary_or_empty(ptr " + bin + ")");
                    auto n = cast(expr(access.args.front()),abi::sdt_int);
                    auto index = w.value("sub i32 " + n.ir + ", 1");
                    if (checkBounds) {
                        auto p = w.value("getelementptr i32, ptr " + bin + ", i32 1");
                        auto size = w.value("load i32, ptr " + p + ", align 1");
                        checkIndex(index, size);
                    }
                    auto data = w.value("getelementptr i32, ptr " + bin + ", i32 2");
                    slot = {u32(abi::sdt_byte),0,w.value("getelementptr i8, ptr " + data + ", i32 " + index),true};
                } else throw Incomplete{};
            } else throw Incomplete{};
        }
        return slot;
    }
    Local memberAddress(const Local &root, u32 id) {
        if (!recordType(root.type) || root.isArray()) throw Incomplete{};
        records.require(root.type);
        const auto &[fields, base] = records.layout(root.type);
        auto it = std::ranges::find(fields, id, &program::Variable::id);
        if (it == fields.end() && input.savedNames) {
            // Module imports or renamed struct members can retain old member IDs while savedNames holds the name.
            // Easy Language identifiers are ASCII case-insensitive (e.g. saved "x" vs member "X").
            const auto &names = input.savedNames->savedNames;
            auto saved = std::ranges::find(names,id,&eobjparse::sections::SavedNameEntry::id);
            if (saved != names.end() && !saved->name.empty()) {
                auto sameName = [](std::string_view a, std::string_view b) {
                    if (a.size() != b.size()) return false;
                    for (size_t k = 0; k < a.size(); ++k) {
                        auto ca = static_cast<unsigned char>(a[k]);
                        auto cb = static_cast<unsigned char>(b[k]);
                        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
                        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
                        if (ca != cb) return false;
                    }
                    return true;
                };
                it = std::ranges::find_if(fields, [&](const auto &field) {
                    return sameName(field.name, saved->name);
                });
                if (it != fields.end() && std::find_if(std::next(it),fields.end(),[&](const auto &field) {
                        return sameName(field.name, saved->name);
                    }) != fields.end()) throw Incomplete{};
            }
        }
        if (it == fields.end()) throw Incomplete{};
        auto instance = w.value("load ptr, ptr " + root.ptr + ", align 1");
        auto ptr = w.value(std::format("getelementptr {}, ptr {}, i32 0, i32 {}",
                                      recordName(root.type), instance, it - fields.begin() + base));
        return {it->type, 0, ptr, true, it->arrayBounds};
    }
    Local arrayAddress(const Local &slot, std::span<const Argument> accessors) {
        if (!slot.isArray()) throw Incomplete{};
        auto array = w.value("load ptr, ptr " + slot.ptr + ", align 1");
        if (records.hostBoundary) {
            auto empty = w.value("icmp eq ptr " + array + ", null");
            auto bad = fresh("array_null"), valid = fresh("array_valid");
            w.line("br i1 " + empty + ", label %" + bad + ", label %" + valid);
            label(bad);
            reportRuntimeError(1, runtimeOffset);
            label(valid);
        }
        auto rank = w.value("load i32, ptr " + array + ", align 1");
        if (accessors.size() > 1 && checkBounds) {
            auto ok = w.value("icmp eq i32 " + rank + ", " + to_string(accessors.size()));
            auto valid = fresh("rank_valid"), invalid = fresh("rank_invalid");
            w.line("br i1 " + ok + ", label %" + valid + ", label %" + invalid);
            label(invalid);
            reportRuntimeError(3, runtimeOffset);
            label(valid);
        }
        string index;
        for (size_t i = 0; i < accessors.size(); ++i) {
            const auto &access = accessors[i];
            if (access.kind != Argument::Kind::Index || access.args.size() != 1) throw Incomplete{};
            auto n = cast(expr(access.args.front()), abi::sdt_int);
            auto offset = w.value("sub i32 " + n.ir + ", 1");
            auto dim = w.value("getelementptr i32, ptr " + array + ", i32 " + to_string(i + 1));
            auto bound = accessors.size() == 1 ? w.value("call i32 @easy_array_length(ptr " + array + ")") : w.value("load i32, ptr " + dim + ", align 1");
            if (checkBounds) checkIndex(offset, bound);
            if (!index.empty()) {
                index = w.value("mul i32 " + index + ", " + bound);
                offset = w.value("add i32 " + index + ", " + offset);
            }
            index = offset;
        }
        auto offset = w.value("add i32 " + rank + ", 1");
        auto data = w.value("getelementptr i32, ptr " + array + ", i32 " + offset);
        return {slot.type, 0, w.value("getelementptr " + string(scalarType(slot.type)) +
                                      ", ptr " + data + ", i32 " + index)};
    }
    string arrayCount(const Local &slot) {
        if (!slot.isArray()) throw Incomplete{};
        auto a = w.value("load ptr, ptr " + slot.ptr + ", align 1");
        return w.value("call i32 @easy_array_length(ptr " + a + ")");
    }
    void assignArray(const Local &dst, const Argument &rhs) {
        if (rhs.kind == Argument::Kind::Variable) {
            auto src = address(rhs);
            if (!src.isArray() || src.type != dst.type) throw Incomplete{};
            auto copy = w.value("call ptr @" + recordOp("copy_array",src.type) + "(ptr " + src.ptr + ")");
            w.line("call void @" + recordOp("release_array",dst.type) + "(ptr " + dst.ptr + ")");
            w.line("store ptr " + copy + ", ptr " + dst.ptr + ", align 1");
        } else if (rhs.kind == Argument::Kind::Call && rhs.accessors.empty() && rhs.library < libraries.size()) {
            runtimeOffset = rhs.callOffset;
            auto result = sdk(rhs.library,rhs.command,rhs.args,dst.type,
                              rhs.receiver.empty() ? nullptr : &rhs.receiver.front());
            w.line("call void @" + recordOp("release_array",dst.type) + "(ptr " + dst.ptr + ")");
            w.line("store ptr " + result.ir + ", ptr " + dst.ptr + ", align 1");
        } else {
            if (rhs.token != TokenByte(Token::ArrayLiteralBegin)) throw Incomplete{};
            // Snapshot each element before the next expression can modify its
            // source. Keep ownership tracked until every expression succeeds.
            std::vector<ScalarValue> values;
            values.reserve(rhs.args.size());
            for (const auto &arg : rhs.args)
                values.push_back(captureOwnedValue(cast(expr(arg), dst.type)));
            for (auto &value : values | std::views::reverse)
                value.ir = takeOrCopyValue(value);
            resize(dst,{to_string(values.size())},"false");
            auto base = w.value("load ptr, ptr " + dst.ptr + ", align 1");
            auto data = w.value("getelementptr i32, ptr " + base + ", i32 2");
            for (size_t i = 0; i < values.size(); ++i) {
                auto slot = w.value("getelementptr " + string(scalarType(dst.type)) + ", ptr " + data + ", i32 " + to_string(i));
                if (recordType(dst.type))
                    w.line("call void @" + recordOp("release", dst.type) + "(ptr " + slot + ")");
                w.line("store " + string(scalarType(dst.type)) + " " + values[i].ir + ", ptr " + slot + ", align 1");
            }
        }
    }
    static bool numericType(u32 type) {
        return (type & 0xffff00ffu) == 0x80000001u;
    }
    bool negativeWideLiteral(const Argument &a) const {
        if (a.kind != Argument::Kind::Call || !keyword(a, ReservedCode::Negate) || a.args.size() != 1)
            return false;
        const auto &magnitude = a.args.front();
        return magnitude.kind == Argument::Kind::UInt64 &&
               magnitude.integer >= (u64{1} << 53) && magnitude.integer <= (u64{1} << 63);
    }
    u32 literalArrayType(const Argument &literal) {
        if (literal.owner != 0u) return literal.owner;
        u32 type = 0;
        for (const auto &item : literal.args) {
            u32 element = 0;
            if (item.kind == Argument::Kind::Empty)
                throw std::runtime_error("错误(10038): 常数集中存在未定义的成员。");
            if (item.kind == Argument::Kind::DateTime) element = abi::sdt_date_time;
            else if (item.kind == Argument::Kind::Boolean) element = abi::sdt_bool;
            else if (item.kind == Argument::Kind::ByteSet) element = abi::sdt_bin;
            else if (item.kind == Argument::Kind::UInt64) element = item.owner ? item.owner : program::WideLiteralType(item.integer);
            else if (item.kind == Argument::Kind::Number && item.owner) element = item.owner;
            else if (negativeWideLiteral(item)) element = abi::sdt_int64;
            else {
                const auto value = semantics::FoldConstant(item,method.name,0,&input);
                if (!value) throw Incomplete{};
                if (value->kind == semantics::Constant::Kind::Text) element = abi::sdt_text;
                else if (value->kind == semantics::Constant::Kind::Number) {
                    const auto n = value->number;
                    element = std::trunc(n) != n || n < INT_MIN || n > INT_MAX ? abi::sdt_double :
                              n >= 0 && n <= 255 ? abi::sdt_byte : abi::sdt_int;
                } else throw Incomplete{};
            }
            if (type && type != element && !(numericType(type) && numericType(element)))
                throw std::runtime_error("错误(10039): 常数集中存在不同数据类型的成员。");
            type = (std::max)(type,element);
        }
        return type ? type : u32(abi::sdt_byte);
    }
    std::optional<u32> sdkArrayResultType(const Argument &value) const {
        if (value.kind != Argument::Kind::Call || !value.accessors.empty() || value.library >= libraries.size())
            return std::nullopt;
        const auto *lib = libraries[value.library];
        if (!lib || !lib->m_pBeginCmdInfo || value.command >= u32(lib->m_nCmdCount)) return std::nullopt;
        const auto &cmd = lib->m_pBeginCmdInfo[value.command];
        if (!cmd.returns_array()) return std::nullopt;
        return sdkQualified(cmd.m_dtRetValType, value.library);
    }
    string arrayArgument(u32 type, const Argument *value) {
        if (type == abi::sdt_all) throw Incomplete{};
        const std::vector<u32> empty{0};
        records.requireArray(type,empty);
        auto tmp = "%" + fresh("arg_array");
        entry << "  " << tmp << " = alloca ptr, align " << stackAlign() << "\n";
        if (value) {
            w.line("store ptr null, ptr " + tmp + ", align 1");
            assignArray({type,0,tmp,false,{},true},*value);
        } else w.line("call void @" + records.arrayInit(type,empty) + "(ptr " + tmp + ")");
        return tmp;
    }
    ScalarValue findFile(const std::vector<Argument> &args) {
        if (args.size() != 2) throw Incomplete{};
        const bool defaultAttributes = args[1].kind == Argument::Kind::Empty;
        auto attr = defaultAttributes ? string("0") : cast(expr(args[1]),abi::sdt_int).ir;
        auto pattern = args[0].kind == Argument::Kind::Empty ? string("null") : cast(expr(args[0]),abi::sdt_text).ir;
        auto result = w.value("call ptr @_krnl_MADir(ptr " + pattern + ", i32 " + attr +
                              ", i32 " + (defaultAttributes ? "1" : "0") + ", ptr %directory_search)");
        temporaries.push_back(result);
        return {u32(abi::sdt_text),result};
    }
    ScalarValue deleteMembers(const std::vector<Argument> &args) {
        if (args.size() != 3) throw Incomplete{};
        auto slot = address(args[0]);
        if (!slot.isArray()) throw Incomplete{};
        auto pos = cast(expr(args[1]),abi::sdt_int);
        auto count = args[2].kind == Argument::Kind::Empty ? string("1") : cast(expr(args[2]),abi::sdt_int).ir;
        auto base = w.value("load ptr, ptr " + slot.ptr + ", align 1");
        auto old = w.value("call i32 @easy_array_length(ptr " + base + ")");
        auto idx = w.value("sub i32 " + pos.ir + ", 1");
        auto in = w.value("icmp ult i32 " + idx + ", " + old);
        auto positive = w.value("icmp sgt i32 " + count + ", 0");
        auto ok = w.value("and i1 " + in + ", " + positive);
        auto yes = fresh("delete_range"), done = fresh("delete_done"), pre = block;
        w.line("br i1 " + ok + ", label %" + yes + ", label %" + done);
        label(yes);
        auto available = w.value("sub i32 " + old + ", " + idx);
        auto all = w.value("icmp uge i32 " + count + ", " + available);
        auto removed = w.value("select i1 " + all + ", i32 " + available + ", i32 " + count);
        auto length = w.value("sub i32 " + old + ", " + removed);
        auto dim = w.value("getelementptr i32, ptr " + base + ", i32 1");
        auto data = w.value("getelementptr i32, ptr " + dim + ", i32 1");
        auto rank = w.value("load i32, ptr " + base + ", align 1");
        auto oldData = w.value("getelementptr i32, ptr " + dim + ", i32 " + rank);
        const string ty = scalarType(slot.type);
        auto byteCount = [&](const string &n) {
            auto end = w.value("getelementptr " + ty + ", ptr null, i32 " + n);
            return w.value("ptrtoint ptr " + end + " to i32");
        };
        // The original flattens the surviving elements to a one-dimensional array.
        w.line("call void @llvm.memmove.p0.p0.i32(ptr " + data + ", ptr " + oldData + ", i32 " + byteCount(idx) + ", i1 false)");
        auto firstRemoved = w.value("getelementptr " + ty + ", ptr " + oldData + ", i32 " + idx);
        auto src = w.value("getelementptr " + ty + ", ptr " + firstRemoved + ", i32 " + removed);
        auto dst = w.value("getelementptr " + ty + ", ptr " + data + ", i32 " + idx);
        if (ownedType(slot.type) || recordType(slot.type)) {
            string release = ownedType(slot.type) ? "easy_release_string_slot" : recordOp("release",slot.type);
            w.line("call void @easy_each_slot(ptr " + firstRemoved + ", i32 " + removed + ", ptr @" + release + ")");
        }
        auto tail = w.value("sub i32 " + available + ", " + removed);
        w.line("call void @llvm.memmove.p0.p0.i32(ptr " + dst + ", ptr " + src + ", i32 " + byteCount(tail) + ", i1 false)");
        w.line("store i32 1, ptr " + base + ", align 1");
        w.line("store i32 " + length + ", ptr " + dim + ", align 1");
        auto size = w.value("add i32 " + byteCount(length) + ", 8");
        auto resized = w.value("call ptr @krnl_MRealloc(ptr " + base + ", i32 " + size + ")");
        w.line("store ptr " + resized + ", ptr " + slot.ptr + ", align 1");
        w.line("br label %" + done);
        label(done);
        return {u32(abi::sdt_int),w.value("phi i32 [ 0, %" + pre + " ], [ " + removed + ", %" + yes + " ]")};
    }
    void insertMembers(const std::vector<Argument> &args, bool insert) {
        if (args.size() != (insert ? 3 : 2)) throw Incomplete{};
        const auto &rhs = args.back();
        std::optional<Local> source;
        ScalarValue value{};
        const bool returnedArray = rhs.kind == Argument::Kind::Call && rhs.accessors.empty() &&
            rhs.library < libraries.size() && libraries[rhs.library] && rhs.command < u32(libraries[rhs.library]->m_nCmdCount) &&
            libraries[rhs.library]->m_pBeginCmdInfo[rhs.command].returns_array();
        if (returnedArray) {
            const auto type = sdkQualified(libraries[rhs.library]->m_pBeginCmdInfo[rhs.command].m_dtRetValType,rhs.library);
            runtimeOffset = rhs.callOffset;
            auto array = sdk(rhs.library,rhs.command,rhs.args,type,rhs.receiver.empty() ? nullptr : &rhs.receiver.front());
            auto slot = "%" + fresh("returned_array");
            entry << "  " << slot << " = alloca ptr, align " << stackAlign() << "\n";
            w.line("store ptr " + array.ir + ", ptr " + slot + ", align 1");
            source = Local{type,0,slot,false,{},true};
        } else if (rhs.kind == Argument::Kind::Variable && !units.contains(rhs.id) && !unitProperty(rhs)) {
            auto slot = address(rhs);
            if (slot.isArray()) source = slot;
            else value = {slot.type,w.value("load " + string(scalarType(slot.type)) + ", ptr " + slot.ptr + ", align 1")};
        } else if (rhs.token != TokenByte(Token::ArrayLiteralBegin)) value = expr(rhs);
        const bool literal = rhs.token == TokenByte(Token::ArrayLiteralBegin);
        if (literal && rhs.args.empty()) return;
        string count = source ? arrayCount(*source) : literal ? to_string(rhs.args.size()) : "1";
        const auto done = fresh("insert_done");
        if (source) {
            auto active = fresh("insert_source");
            auto empty = w.value("icmp eq i32 " + count + ", 0");
            w.line("br i1 " + empty + ", label %" + done + ", label %" + active);
            label(active);
        }
        string index;
        if (insert) index = w.value("sub i32 " + cast(expr(args[1]),abi::sdt_int).ir + ", 1");
        auto dst = address(args[0]);
        auto previous = arrayCount(dst);
        if (insert) {
            auto move = fresh("insert_range");
            auto valid = w.value("icmp ule i32 " + index + ", " + previous);
            w.line("br i1 " + valid + ", label %" + move + ", label %" + done);
            label(move);
        } else index = previous;
        if (source && source->type != dst.type) throw Incomplete{};
        const string ty = scalarType(dst.type);
        // Copy before resizing: the source elements can belong to the destination.
        string copy;
        if (literal) {
            const auto element = literalArrayType(rhs);
            if (element != dst.type && !(numericType(element) && numericType(dst.type)))
                throw std::runtime_error(std::format("错误(10044): 不能将“{} 数组”数据转换到“{} 数组”数据。",
                    program::BuiltinTypeName(element), program::BuiltinTypeName(dst.type)));
            const auto tmp = arrayArgument(dst.type,&rhs);
            copy = w.value("load ptr, ptr " + tmp + ", align 1");
        } else if (source) {
            copy = w.value("call ptr @" + recordOp("copy_array",dst.type) + "(ptr " + source->ptr + ")");
        } else {
            auto converted = cast(value, dst.type);
            // 插入成员在越界分支上不会执行到此，保留深拷贝以免在越界路径泄漏临时值；加入成员无条件写入可直接移动。
            copy = insert ? copyValue(converted) : takeOrCopyValue(converted);
        }
        auto size = w.value("add i32 " + previous + ", " + count);
        resize(dst,{size},"true",false);
        auto base = w.value("load ptr, ptr " + dst.ptr + ", align 1");
        auto data = w.value("getelementptr i32, ptr " + base + ", i32 2");
        auto cell = w.value("getelementptr " + ty + ", ptr " + data + ", i32 " + index);
        auto byteCount = [&](const string &n) {
            auto end = w.value("getelementptr " + ty + ", ptr null, i32 " + n);
            return w.value("ptrtoint ptr " + end + " to i32");
        };
        if (insert) {
            auto bytes = byteCount(w.value("sub i32 " + previous + ", " + index));
            auto next = w.value("getelementptr " + ty + ", ptr " + cell + ", i32 " + count);
            w.line("call void @llvm.memmove.p0.p0.i32(ptr " + next + ", ptr " + cell + ", i32 " + bytes + ", i1 false)");
        }
        if (source || literal) {
            auto rank = w.value("load i32, ptr " + copy + ", align 1");
            auto header = w.value("add i32 " + rank + ", 1");
            auto items = w.value("getelementptr i32, ptr " + copy + ", i32 " + header);
            w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + cell + ", ptr " + items + ", i32 " + byteCount(count) + ", i1 false)");
            w.line("call void @krnl_MFree(ptr " + copy + ")");
        } else w.line("store " + ty + " " + copy + ", ptr " + cell + ", align 1");
        if (insert || source) {
            w.line("br label %" + done);
            label(done);
        }
        if (returnedArray)
            w.line("call void @" + recordOp("release_array",source->type) + "(ptr " + source->ptr + ")");
    }
    void resize(const Local &slot, const std::vector<string> &bounds, const string &keep, bool initialize = true) {
        if (!slot.isArray() || bounds.empty()) throw Incomplete{};
        auto shape = "%" + fresh("new_bounds");
        entry << "  " << shape << " = alloca i32, i32 " << bounds.size() << ", align 4\n";
        for (size_t i = 0; i < bounds.size(); ++i) {
            auto cell = w.value("getelementptr i32, ptr " + shape + ", i32 " + to_string(i));
            w.line("store i32 " + bounds[i] + ", ptr " + cell + ", align 1");
        }
        const auto type = slot.type;
        string init = "null", destroy = ownedType(type) ? "@easy_release_string_slot" : "null";
        if (recordType(type)) {
            records.require(type);
            if (initialize) init = "@" + recordOp("new", type);
            destroy = "@" + recordOp("release", type);
        }
        const string width = "ptrtoint (ptr getelementptr (" + string(scalarType(type)) + ", ptr null, i32 1) to i32)";
        checkedOperation(std::format("call i1 @easy_resize(ptr {}, ptr {}, i32 {}, i32 {}, i1 {}, ptr {}, ptr {}, i32 {}, i32 {})",
                                     slot.ptr, shape, bounds.size(), width, keep, init, destroy, method.id, runtimeOffset));
        if (recordType(type)) guardHostCall();
    }
