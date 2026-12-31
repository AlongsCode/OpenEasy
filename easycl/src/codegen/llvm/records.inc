// Included inside llvm_ir with the common IR writer and scalar types in scope.
string recordName(u32 id) { return std::format("%easy_record_{:08X}", id); }
string recordOp(std::string_view op, u32 id) { return std::format("easy_{}_{:08X}", op, id); }

struct RecordEmitter : IrTypes {
    const program::ProgramModel &model;
    const program::ClassModel &classes;
    const projection::Input &input;
    const std::vector<const char *const *> &symbols;
    std::set<string> &commands;
    std::vector<std::pair<u32,string>> &literals;
    std::set<std::pair<u32,u32>> &usedCommands;
    std::vector<u32> &methods;
    std::function<bool(const program::Handler &)> hasMachineCode;
    std::function<bool(const program::Handler &)> usesIsMissing;
    std::vector<string> &warnings;
    bool rawAnyParameters(const program::Handler &h) const {
        return std::ranges::any_of(h.argumentVariables,[](const auto &v) {
            return v.type == abi::sdt_all && !(v.flags & (2 | 8));
        }) && hasMachineCode(h);
    }
    bool rawAnyOptional8Byte(const program::Handler &h) const {
        return rawAnyParameters(h) && (!usesIsMissing || !usesIsMissing(h));
    }
    std::set<u32> requested;
    std::vector<u32> types;
    struct Layout {
        std::vector<program::Variable> fields;
        size_t header;
    };
    std::map<u32, Layout> layouts;
    std::ostringstream definitions;
    bool usedCoroutines = false;
    bool hostBoundary = false;
    bool usedTextCompare = false;
    bool usedBoundaryEncoding = false;
    bool usedDllTextPtrCheck = false;
    std::set<u32> subptrThunks;
    std::set<u32> universalEventMethods;
    std::set<std::pair<u32, u32>> universalEventBindings;
    std::set<u32> transcodeRequested;
    std::vector<u32> transcodeOrder;

    bool isTranscodableRecord(u32 type) const {
        if (edk::ids::KindByte(type) == 0x41u) return true;
        const auto *sdk = sdkTypeInfo(type);
        return sdk && !isCoreComObject(type) && !isCoreVariant(type) && !windowUnitType(type) &&
               !abi::HasFlag(sdk->m_dwState, abi::DataTypeState::Enum | abi::DataTypeState::Error) &&
               sdk->m_nElementCount > 0;
    }
    bool isNativeDllRecord(u32 type) const {
        if (edk::ids::KindByte(type) == 0x41u) return true;
        return isTranscodableRecord(type) &&
               !hasSdkLifetime(type, abi::CommandState::ObjectConstruct) &&
               !hasSdkLifetime(type, abi::CommandState::ObjectFree);
    }
    edk::attrs::StructPackMode dataTypePackMode(u32 type) const {
        if (!input.extendedAttributes || edk::ids::KindByte(type) != 0x41u)
            return edk::attrs::StructPackMode::Default;
        for (const auto *ea : input.extendedAttributes->FindForTarget(type, 0u)) {
            if (ea->targetKind != eobjparse::sections::AttrTargetKind::DataType)
                continue;
            if (edk::attrs::matches_attr_name("对齐长度", "pack", ea->name)) {
                if (const auto mode = edk::attrs::try_parse_struct_pack(
                        ea->value, edk::attrs::StructPackMode::Natural))
                    return *mode;
            }
        }
        return edk::attrs::StructPackMode::Default;
    }
    const char *handlerCallingConvention(const program::Handler &h) const {
        return callingConventionIr(handlerCallingConventionMode(h, input));
    }
    std::string decorateHandlerArgs(const program::Handler &h, std::string_view argList) const {
        return decorateCallingConventionArgs(argList, handlerCallingConventionMode(h, input));
    }
    bool recordContainsText(u32 type, std::set<u32> &visited) {
        if (!isTranscodableRecord(type)) return false;
        if (!visited.insert(type).second) return false;
        const auto &fields = layout(type).fields;
        for (const auto &f : fields) {
            if (f.type == abi::sdt_text || f.type == abi::sdt_all) return true;
            if (recordContainsText(f.type, visited)) return true;
        }
        return false;
    }
    bool recordContainsText(u32 type) {
        std::set<u32> visited;
        return recordContainsText(type, visited);
    }
    void requireTranscode(u32 id) {
        if (!isTranscodableRecord(id)) return;
        require(id);
        usedBoundaryEncoding = true;
        if (transcodeRequested.insert(id).second) {
            const auto &lay = layout(id);
            for (const auto &f : lay.fields) {
                if (recordContainsText(f.type))
                    requireTranscode(f.type);
            }
            transcodeOrder.push_back(id);
        }
    }
    string emitRecordTranscodes() {
        if (transcodeOrder.empty()) return {};
        std::ostringstream out;
        for (u32 id : transcodeOrder) {
            const auto &lay = layout(id);
            const auto rec = recordName(id);
            out << "define internal void @" << recordOp("rec_transcode", id)
                << "(ptr %obj, i32 %cp, i1 %to_utf8) {\nentry:\n"
                << "  %nil = icmp eq ptr %obj, null\n"
                << "  br i1 %nil, label %done, label %body\nbody:\n";
            Writer w;
            for (size_t i = 0; i < lay.fields.size(); ++i) {
                const auto &f = lay.fields[i];
                const string idx = to_string(i);
                const bool isText = f.type == abi::sdt_text;
                const bool isAny = f.type == abi::sdt_all;
                const bool isNested = !isText && !isAny && recordContainsText(f.type);
                if (!isText && !isAny && !isNested) continue;
                auto fieldPtr = w.value("getelementptr " + rec + ", ptr %obj, i32 0, i32 " + to_string(i + lay.header));
                if (!f.dimensions) {
                    if (isText) {
                        auto old = w.value("load ptr, ptr " + fieldPtr + ", align 1");
                        auto isNull = w.value("icmp eq ptr " + old + ", null");
                        const string lWork = "f" + idx + "_work", lDec = "f" + idx + "_dec",
                                     lEnc = "f" + idx + "_enc", lStore = "f" + idx + "_store",
                                     lNext = "f" + idx + "_next";
                        w.line("br i1 " + isNull + ", label %" + lNext + ", label %" + lWork);
                        w.out << lWork << ":\n";
                        w.line("br i1 %to_utf8, label %" + lDec + ", label %" + lEnc);
                        w.out << lDec << ":\n";
                        auto dec = w.value("call ptr @easy_boundary_native_to_utf8(ptr " + old + ", i32 %cp)");
                        w.line("br label %" + lStore);
                        w.out << lEnc << ":\n";
                        auto enc = w.value("call ptr @easy_boundary_utf8_to_native(ptr " + old + ", i32 %cp, i32 0)");
                        w.line("br label %" + lStore);
                        w.out << lStore << ":\n";
                        auto conv = w.value("phi ptr [ " + dec + ", %" + lDec + " ], [ " + enc + ", %" + lEnc + " ]");
                        w.line("call void @easy_boundary_free_text(ptr " + old + ")");
                        w.line("store ptr " + conv + ", ptr " + fieldPtr + ", align 1");
                        w.line("br label %" + lNext);
                        w.out << lNext << ":\n";
                    } else if (isAny) {
                        w.line("call void @easy_boundary_any_transcode_slot(ptr " + fieldPtr + ", i32 %cp, i1 %to_utf8)");
                    } else if (isNested) {
                        auto child = w.value("load ptr, ptr " + fieldPtr + ", align 1");
                        w.line("call void @" + recordOp("rec_transcode", f.type) + "(ptr " + child + ", i32 %cp, i1 %to_utf8)");
                    }
                } else {
                    if (isText) {
                        auto oldArr = w.value("load ptr, ptr " + fieldPtr + ", align 1");
                        auto isNull = w.value("icmp eq ptr " + oldArr + ", null");
                        const string lWork = "fa" + idx + "_work", lNext = "fa" + idx + "_next";
                        w.line("br i1 " + isNull + ", label %" + lNext + ", label %" + lWork);
                        w.out << lWork << ":\n";
                        auto newArr = w.value("call ptr @easy_boundary_text_array_transcode(ptr " + oldArr + ", i32 %cp, i1 %to_utf8)");
                        w.line("call void @easy_boundary_free_text_array(ptr " + oldArr + ")");
                        w.line("store ptr " + newArr + ", ptr " + fieldPtr + ", align 1");
                        w.line("br label %" + lNext);
                        w.out << lNext << ":\n";
                    } else if (isNested) {
                        auto arr = w.value("load ptr, ptr " + fieldPtr + ", align 1");
                        w.line("call void @" + recordOp("rec_array_transcode", f.type) + "(ptr " + arr + ", i32 %cp, i1 %to_utf8)");
                    }
                }
            }
            w.line("br label %done");
            out << w.out.str() << "done:\n  ret void\n}\n";

            out << "define internal void @" << recordOp("rec_array_transcode", id)
                << "(ptr %arr, i32 %cp, i1 %to_utf8) {\nentry:\n"
                << "  %nil = icmp eq ptr %arr, null\n"
                << "  br i1 %nil, label %done, label %live\nlive:\n"
                << "  %count = call i32 @easy_array_length(ptr %arr)\n"
                << "  %rank = load i32, ptr %arr, align 1\n"
                << "  %hdr = add i32 %rank, 1\n"
                << "  %data = getelementptr i32, ptr %arr, i32 %hdr\n"
                << "  br label %test\ntest:\n"
                << "  %i = phi i32 [ 0, %live ], [ %next, %loop ]\n"
                << "  %more = icmp ult i32 %i, %count\n"
                << "  br i1 %more, label %loop, label %done\nloop:\n"
                << "  %slot = getelementptr ptr, ptr %data, i32 %i\n"
                << "  %elem = load ptr, ptr %slot, align 1\n"
                << "  call void @" << recordOp("rec_transcode", id) << "(ptr %elem, i32 %cp, i1 %to_utf8)\n"
                << "  %next = add i32 %i, 1\n"
                << "  br label %test\ndone:\n  ret void\n}\n";

            // Safe release for external .fne-originated records (uses krnl_MFreeSafe for text/bin/array/record).
            out << "define internal void @" << recordOp("rec_release_safe", id) << "(ptr %slot) {\nentry:\n";
            if (lay.header != 0 || hasSdkLifetime(id, abi::CommandState::ObjectFree)) {
                out << "  call void @" << recordOp("release", id) << "(ptr %slot)\n"
                    << "  ret void\n}\n";
            } else {
                out << "  %object = load ptr, ptr %slot, align 1\n"
                    << "  %empty = icmp eq ptr %object, null\n"
                    << "  br i1 %empty, label %done, label %live\nlive:\n";
                Writer rw;
                for (size_t i = 0; i < lay.fields.size(); ++i) {
                    const auto &f = lay.fields[i];
                    const u32 type = f.type;
                    const bool isText = type == abi::sdt_text;
                    const bool isBin = type == abi::sdt_bin;
                    const bool isRec = recordType(type);
                    if (!f.dimensions && !isRec && !isText && !isBin) continue;
                    auto fieldPtr = rw.value("getelementptr " + rec + ", ptr %object, i32 0, i32 " + to_string(i));
                    if (f.dimensions) {
                        if (isText) {
                            auto arr = rw.value("load ptr, ptr " + fieldPtr + ", align 1");
                            rw.line("call void @easy_boundary_free_text_array(ptr " + arr + ")");
                            rw.line("store ptr null, ptr " + fieldPtr + ", align 1");
                        } else if (recordContainsText(type)) {
                            auto arr = rw.value("load ptr, ptr " + fieldPtr + ", align 1");
                            const string idx = to_string(i);
                            auto nil = rw.value("icmp eq ptr " + arr + ", null");
                            rw.line("br i1 " + nil + ", label %ra_done" + idx + ", label %ra_live" + idx);
                            rw.out << "ra_live" << idx << ":\n";
                            auto cnt = rw.value("call i32 @easy_array_length(ptr " + arr + ")");
                            auto rank = rw.value("load i32, ptr " + arr + ", align 1");
                            auto hdr = rw.value("add i32 " + rank + ", 1");
                            auto data = rw.value("getelementptr i32, ptr " + arr + ", i32 " + hdr);
                            rw.line("br label %ra_test" + idx);
                            rw.out << "ra_test" << idx << ":\n";
                            auto cur = rw.value("phi i32 [ 0, %ra_live" + idx + " ], [ %ra_next" + idx + ", %ra_loop" + idx + " ]");
                            auto more = rw.value("icmp ult i32 " + cur + ", " + cnt);
                            rw.line("br i1 " + more + ", label %ra_loop" + idx + ", label %ra_free" + idx);
                            rw.out << "ra_loop" << idx << ":\n";
                            auto eslot = rw.value("getelementptr ptr, ptr " + data + ", i32 " + cur);
                            rw.line("call void @" + recordOp("rec_release_safe", type) + "(ptr " + eslot + ")");
                            rw.line("%ra_next" + idx + " = add i32 " + cur + ", 1");
                            rw.line("br label %ra_test" + idx);
                            rw.out << "ra_free" << idx << ":\n";
                            rw.value("call i32 @krnl_MFreeSafe(ptr " + arr + ")");
                            rw.line("store ptr null, ptr " + fieldPtr + ", align 1");
                            rw.line("br label %ra_done" + idx);
                            rw.out << "ra_done" << idx << ":\n";
                        } else {
                            rw.line("call void @" + recordOp("release_array", type) + "(ptr " + fieldPtr + ")");
                        }
                    } else if (isText) {
                        auto p = rw.value("load ptr, ptr " + fieldPtr + ", align 1");
                        rw.line("call void @easy_boundary_free_text(ptr " + p + ")");
                    } else if (isBin) {
                        auto p = rw.value("load ptr, ptr " + fieldPtr + ", align 1");
                        rw.value("call i32 @krnl_MFreeSafe(ptr " + p + ")");
                    } else if (recordContainsText(type)) {
                        rw.line("call void @" + recordOp("rec_release_safe", type) + "(ptr " + fieldPtr + ")");
                    } else if (isRec) {
                        rw.line("call void @" + recordOp("release", type) + "(ptr " + fieldPtr + ")");
                    }
                }
                rw.value("call i32 @krnl_MFreeSafe(ptr %object)");
                rw.line("store ptr null, ptr %slot, align 1");
                rw.line("br label %done");
                out << rw.out.str() << "done:\n  ret void\n}\n";
            }
        }
        return out.str();
    }

    void requireMethod(u32 id) {
        if (!model.FindHandler(id)) throw Incomplete{};
        if (std::ranges::find(methods, id) == methods.end()) methods.push_back(id);
    }
    void require(u32 type) {
        if (requested.insert(type).second) types.push_back(type);
    }
    bool derives(u32 actual, u32 base) const {
        if (edk::ids::AssemblyKindOf(actual) != edk::ids::AssemblyKind::Class) return false;
        const auto *info = classes.Find(actual);
        return info && std::ranges::find(info->chain, base) != info->chain.end();
    }
    bool isSelf(u32 id, const program::Handler &method) const {
        if (edk::ids::AssemblyKindOf(method.assembly) != edk::ids::AssemblyKind::Class || !input.savedNames) return false;
        const auto &names = input.savedNames->savedNames;
        return std::ranges::any_of(names, [&](const auto &n) { return n.id == id && n.name == "_自身"; });
    }
    const Layout &layout(u32 id) {
        if (auto it = layouts.find(id); it != layouts.end()) return it->second;
        Layout result{};
        if (edk::ids::AssemblyKindOf(id) == edk::ids::AssemblyKind::Class) {
            auto *info = classes.Find(id);
            if (!info || info->classId != id) throw Incomplete{};
            result.header = 1;
            for (auto type : std::views::reverse(info->chain)) {
                const auto &vars = model.FindAssembly(type)->variableList;
                for (size_t i = 0; i < vars.size(); ++i)
                    if (i || !(vars[i].flags & 0x40)) result.fields.push_back(vars[i]);
            }
        } else if (const auto *sdk = sdkTypeInfo(id)) {
            if (!isCoreComObject(id) && !isCoreVariant(id)) {
                for (int i = 0; i < sdk->m_nElementCount; ++i) {
                    const auto &e = sdk->m_pElementBegin[i];
                    program::Variable field;
                    field.id = u32(i+1);
                    field.type = sdkQualified(e.m_dtType,(id >> 16)-1);
                    if (e.m_pArySpec) {
                        field.dimensions = static_cast<u8>(e.m_pArySpec[0]);
                        field.arrayBounds.resize(field.dimensions);
                        if (field.dimensions)
                            std::memcpy(field.arrayBounds.data(),e.m_pArySpec + 1,field.dimensions * sizeof(u32));
                    }
                    result.fields.push_back(std::move(field));
                }
            }
        } else {
            auto it = std::ranges::find(model.dataTypes, id, &program::DataType::id);
            if (it == model.dataTypes.end()) throw Incomplete{};
            result.fields = eobjparse::sections::DecodeVariables(
                it->memberCount, {it->membersRaw.data(), it->membersRaw.size()}, input.systemInfo->charset);
            if (result.fields.size() != it->memberCount ||
                std::ranges::any_of(result.fields, [](const auto& f) { return !f.decoded; }))
                throw Incomplete{};
            for (auto &field : result.fields) {
                if (field.type == 0) field.type = abi::sdt_int;
                if (field.dimensions > 200u) {
                    field.dimensions = 0;
                    field.arrayBounds.clear();
                }
            }
        }
        return layouts.emplace(id, std::move(result)).first->second;
    }
    size_t virtualSlot(u32 type, u32 method) const {
        const auto *info = classes.Find(type);
        if (!info) throw Incomplete{};
        auto it = std::ranges::find(info->methods, method, &program::ClassMethod::handlerId);
        if (it == info->methods.end()) throw Incomplete{};
        return 2 + (it - info->methods.begin());
    }
    bool hasSdkLifetime(u32 type, abi::CommandState state) const {
        const auto *sdk = sdkTypeInfo(type);
        if (!sdk) return false;
        const auto slot = ((type & ~0x20000000u) >> 16) - 1;
        if (slot >= libraries.size() || !libraries[slot] || !libraries[slot]->m_pBeginCmdInfo) return false;
        const auto &lib = *libraries[slot];
        for (int i = 0; i < sdk->m_nCmdCount; ++i) {
            const auto cmd = sdk->m_pnCmdsIndex[i];
            if (cmd >= 0 && cmd < lib.m_nCmdCount &&
                abi::HasFlag(lib.m_pBeginCmdInfo[cmd].m_wState, state))
                return true;
        }
        return false;
    }
    bool sdkLifetime(Writer &w, u32 type, abi::CommandState state, bool copy) {
        const auto slot = (type >> 16) - 1, index = (type & 0xffff) - 1;
        if (slot >= libraries.size() || !libraries[slot] || index >= u32(libraries[slot]->m_nDataTypeCount))
            throw Incomplete{};
        auto &sdk = *libraries[slot];
        const auto &desc = sdk.m_pDataType[index];
        for (int i = 0; i < desc.m_nCmdCount; ++i) {
            const auto cmd = desc.m_pnCmdsIndex[i];
            if (cmd < 0 || cmd >= sdk.m_nCmdCount) throw Incomplete{};
            if (!abi::HasFlag(sdk.m_pBeginCmdInfo[cmd].m_wState, state)) continue;
            string name;
            if (!isDynamicLink()) {
                if (!symbols[slot] || reinterpret_cast<uintptr_t>(symbols[slot][cmd]) < 0x10000 || !*symbols[slot][cmd]) throw Incomplete{};
                name = "\"" + llvmBytes(symbols[slot][cmd]) + "\"";
                commands.insert(name);
            }
            usedCommands.emplace(slot, cmd);
            const int n = copy ? 2 : 1;
            auto args = w.value("alloca %MDATA_INF, i32 " + to_string(n) + ", align " + string(stackAlign()));
            for (int j = 0; j < n; ++j) {
                auto arg = w.value("getelementptr %MDATA_INF, ptr " + args + ", i32 " + to_string(j));
                w.line("store %MDATA_INF zeroinitializer, ptr " + arg + ", align 1");
                w.line("store ptr " + string(j ? "%source" : "%object") + ", ptr " + arg + ", align 1");
                auto tag = w.value("getelementptr %MDATA_INF, ptr " + arg + ", i32 0, i32 1");
                w.line("store i32 " + to_string(type) + ", ptr " + tag + ", align 1");
            }
            auto ret = w.value("alloca %MDATA_INF, align " + string(stackAlign()));
            if (isDynamicLink()) {
                w.line(std::format("call void @easy_dyn_call_lib_cmd(i32 {}, i32 {}, ptr {}, i32 {}, ptr {})",
                                   slot, cmd, ret, n, args));
            } else {
                w.line("call void @" + name + "(ptr " + ret + ", i32 " + to_string(n) + ", ptr " + args + ")");
            }
            return true;
        }
        return false;
    }

    std::map<u32, std::set<std::vector<u32>>> arrays;
    void requireArray(u32 type, std::span<const u32> shape) {
        if (shape.empty()) throw Incomplete{};
        arrays[type].emplace(shape.begin(), shape.end());
        if (recordType(type)) require(type);
    }
    string arrayInit(u32 type, std::span<const u32> shape) const {
        string name = recordOp("new_array", type);
        for (u32 n : shape) name += "_" + to_string(n);
        return name;
    }
    string emitArrays() {
        std::ostringstream out;
        for (const auto &[type, shapes] : arrays) {
            const string element = scalarType(type);
            const bool managed = recordType(type), owned = managed || type == abi::sdt_text || type == abi::sdt_bin;
            for (const auto &shape : shapes) {
                const auto a = fixedArray(type, shape, shape.size());
                out << "define internal void @" << arrayInit(type, shape) << "(ptr %slot) {\n";
                Writer w;
                const u32 header = (shape.size() + 1) * 4;
                auto end = w.value("getelementptr " + element + ", ptr null, i32 " + to_string(a.count));
                auto bytes = w.value("ptrtoint ptr " + end + " to i32");
                auto total = w.value("add i32 " + bytes + ", " + to_string(header));
                auto base = w.value("call ptr @krnl_MMalloc(i32 " + total + ")");
                w.line("store ptr " + base + ", ptr %slot, align 1");
                w.line("store i32 " + to_string(shape.size()) + ", ptr " + base + ", align 1");
                for (size_t i = 0; i < shape.size(); ++i) {
                    auto dim = w.value("getelementptr i32, ptr " + base + ", i32 " + to_string(i+1));
                    w.line("store i32 " + to_string(shape[i]) + ", ptr " + dim + ", align 1");
                }
                auto data = w.value("getelementptr i8, ptr " + base + ", i32 " + to_string(header));
                w.line("call void @llvm.memset.p0.i32(ptr " + data + ", i8 0, i32 " + bytes + ", i1 false)");
                if (managed)
                    w.line("call void @easy_each_slot(ptr " + data + ", i32 " + to_string(a.count) +
                           ", ptr @" + recordOp("new", type) + ")");
                w.line("ret void");
                out << w.out.str() << "}\n";
            }
            for (bool clone : {false, true}) {
                out << "define internal " << (clone ? "ptr" : "void") << " @"
                    << recordOp(clone ? "copy_array" : "release_array", type) << "(ptr %slot) {\nentry:\n";
                Writer w;
                auto base = w.value("load ptr, ptr %slot, align 1");
                auto nil = w.value("icmp eq ptr " + base + ", null");
                w.line("br i1 " + nil + ", label %empty, label %live");
                w.out << "empty:\n  ret " << (clone ? "ptr null" : "void") << "\nlive:\n";
                auto count = w.value("call i32 @easy_array_length(ptr " + base + ")");
                auto rank = w.value("load i32, ptr " + base + ", align 1");
                auto index = w.value("add i32 " + rank + ", 1");
                auto data = w.value("getelementptr i32, ptr " + base + ", i32 " + index);
                string newbase, newdata;
                if (clone) {
                    auto end = w.value("getelementptr " + element + ", ptr " + data + ", i32 " + count);
                    auto hi = w.value("ptrtoint ptr " + end + " to i32");
                    auto lo = w.value("ptrtoint ptr " + base + " to i32");
                    auto total = w.value("sub i32 " + hi + ", " + lo);
                    newbase = w.value("call ptr @krnl_MMalloc(i32 " + total + ")");
                    w.line("call void @llvm.memcpy.p0.p0.i32(ptr " + newbase + ", ptr " + base + ", i32 " + total + ", i1 false)");
                    newdata = w.value("getelementptr i32, ptr " + newbase + ", i32 " + index);
                }
                if (owned) {
                    w.line("br label %test");
                    w.out << "test:\n";
                    auto i = w.value("phi i32 [0, %live], [%next, %body]");
                    auto more = w.value("icmp ult i32 " + i + ", " + count);
                    w.line("br i1 " + more + ", label %body, label %done");
                    w.out << "body:\n";
                    auto slot = w.value("getelementptr ptr, ptr " + data + ", i32 " + i);
                    if (!clone && managed) w.line("call void @" + recordOp("release", type) + "(ptr " + slot + ")");
                    else {
                        auto value = w.value("load ptr, ptr " + slot + ", align 1");
                        if (!clone) w.line("call void @krnl_MFree(ptr " + value + ")");
                        else {
                            auto copy = w.value(managed ? "call ptr @" + recordOp("copy", type) + "(ptr " + value + ")" :
                                                "call ptr @easy_copy(ptr " + value + ", i1 " + (type == abi::sdt_bin ? "true)" : "false)"));
                            auto dst = w.value("getelementptr ptr, ptr " + newdata + ", i32 " + i);
                            w.line("store ptr " + copy + ", ptr " + dst + ", align 1");
                        }
                    }
                    w.line("%next = add i32 " + i + ", 1");
                    w.line("br label %test");
                    w.out << "done:\n";
                }
                if (clone) w.line("ret ptr " + newbase);
                else {
                    w.line("call void @krnl_MFree(ptr " + base + ")");
                    w.line("store ptr null, ptr %slot, align 1");
                    w.line("ret void");
                }
                out << w.out.str() << "}\n";
            }
        }
        return out.str();
    }
    std::vector<u32> deferredVtables;
    std::set<u32> structDescRequested;
    std::vector<u32> structDescOrder;

    static string stripAttrQuotes(std::string_view sv) {
        while (!sv.empty() && static_cast<unsigned char>(sv.front()) <= 0x20u) sv.remove_prefix(1);
        while (!sv.empty() && static_cast<unsigned char>(sv.back()) <= 0x20u) sv.remove_suffix(1);
        if (sv.size() >= 2 && sv.front() == '"' && sv.back() == '"')
            return string(sv.substr(1, sv.size() - 2));
        if (sv.size() >= 6 && sv.starts_with("\xE2\x80\x9C") && sv.ends_with("\xE2\x80\x9D"))
            return string(sv.substr(3, sv.size() - 6));
        return string(sv);
    }

    u8 reflectTypeKind(u32 type) const {
        using edk::reflect::TypeKind;
        switch (type) {
            case abi::sdt_byte:      return static_cast<u8>(TypeKind::Byte);
            case abi::sdt_short:     return static_cast<u8>(TypeKind::Short);
            case abi::sdt_uint16:    return static_cast<u8>(TypeKind::UInt16);
            case abi::sdt_int:       return static_cast<u8>(TypeKind::Int);
            case abi::sdt_uint32:    return static_cast<u8>(TypeKind::UInt32);
            case abi::sdt_int64:     return static_cast<u8>(TypeKind::Int64);
            case abi::sdt_uint64:    return static_cast<u8>(TypeKind::UInt64);
            case abi::sdt_int_ptr:   return static_cast<u8>(TypeKind::IntPtr);
            case abi::sdt_ptr:       return static_cast<u8>(TypeKind::UIntPtr);
            case abi::sdt_float:     return static_cast<u8>(TypeKind::Float);
            case abi::sdt_double:    return static_cast<u8>(TypeKind::Double);
            case abi::sdt_bool:      return static_cast<u8>(TypeKind::Bool);
            case abi::sdt_date_time: return static_cast<u8>(TypeKind::DateTime);
            case abi::sdt_text:      return static_cast<u8>(TypeKind::Text);
            case abi::sdt_bin:       return static_cast<u8>(TypeKind::Bin);
            case abi::kJsonDataType: return static_cast<u8>(TypeKind::Json);
            default:
                if (edk::ids::KindByte(type) == 0x41u)
                    return static_cast<u8>(TypeKind::Struct);
                if (const auto *sdk = sdkTypeInfo(type); sdk && abi::HasFlag(sdk->m_dwState, abi::DataTypeState::Enum))
                    return static_cast<u8>(TypeKind::Int);
                return static_cast<u8>(TypeKind::Void);
        }
    }

    string requireStructDesc(u32 id) {
        if (edk::ids::KindByte(id) != 0x41u) throw Incomplete{};
        require(id);
        if (structDescRequested.insert(id).second) {
            const auto &lay = layout(id);
            for (const auto &f : lay.fields) {
                if (edk::ids::KindByte(f.type) == 0x41u)
                    requireStructDesc(f.type);
            }
            structDescOrder.push_back(id);
        }
        return "@" + recordOp("struct_desc", id);
    }

    // Use the same flattened layouts for CodeView maps and device-side hooks.
    // SDK objects may have private native state rather than declared fields.
    std::vector<source_debug::wire::DebugField> debugFields() const {
        std::vector<source_debug::wire::DebugField> result;
        for (const auto &[id, record] : layouts) {
            if (!userRecord(id)) continue;
            u32 offset = record.header ? irBytes("ptr") : 0;
            for (const auto &f : record.fields) {
                result.push_back({id, f.id, f.type, offset, irBytes(scalarType(f.type)),
                                  debugFlags(f.type, f.dimensions != 0)});
                offset += irBytes(fieldType(f));
            }
        }
        return result;
    }

    string emitStructDescs() {
        if (structDescOrder.empty()) return {};
        std::ostringstream out;
        const u32 ptrBytes = target.pointerBytes();
        const char *ptrAlign = target.is64Bit() ? "8" : "4";
        const u32 fieldSize = 4u * ptrBytes + 24u;
        const u32 descSize  = 5u * ptrBytes + 32u;
        out << "%EasyFieldDesc = type { ptr, ptr, ptr, i32, i32, i32, i8, i8, i16, ptr, i32, i32 }\n"
               "%EasyStructDesc = type { ptr, ptr, ptr, ptr, i32, i32, i32, i32, i32, i32, ptr, i32, i32 }\n";
        size_t strIdx = 0;
        size_t attrArrIdx = 0;
        auto emitUtf8Str = [&](std::string_view utf8) -> string {
            const string sym = std::format("@.easy_rstr_{}", strIdx++);
            out << sym << " = private unnamed_addr constant [" << (utf8.size() + 1)
                << " x i8] c\"" << llvmBytes(utf8) << "\\00\", align 1\n";
            return sym;
        };
        auto emitAttrKvArray = [&](u32 targetId, u32 ownerId) -> std::pair<string, u32> {
            if (!input.extendedAttributes) return {"null", 0u};
            const auto found = input.extendedAttributes->FindForTarget(targetId, ownerId);
            if (found.empty()) return {"null", 0u};
            std::vector<string> kvEntries;
            kvEntries.reserve(found.size());
            for (const auto *ea : found) {
                if (!ea || ea->name.empty()) continue;
                const string kSym = emitUtf8Str(ea->name);
                const string vSym = emitUtf8Str(ea->value);
                kvEntries.push_back(std::format("%EasyAttrKv {{ ptr {}, ptr {} }}", kSym, vSym));
            }
            if (kvEntries.empty()) return {"null", 0u};
            const string arrSym = std::format("@.easy_rattrs_{}", attrArrIdx++);
            out << arrSym << " = private constant [" << kvEntries.size() << " x %EasyAttrKv] [\n";
            for (size_t i = 0; i < kvEntries.size(); ++i)
                out << (i ? ",\n  " : "  ") << kvEntries[i];
            out << "\n], align " << ptrAlign << "\n";
            return {arrSym, static_cast<u32>(kvEntries.size())};
        };
        for (u32 id : structDescOrder) {
            const auto dtIt = std::ranges::find(model.dataTypes, id, &program::DataType::id);
            const string dtName = (dtIt != model.dataTypes.end()) ? dtIt->name : std::format("Struct_{:08X}", id);
            const string dtNameSym = emitUtf8Str(dtName);
            const auto [dtAttrsSym, dtAttrsCnt] = emitAttrKvArray(id, 0u);
            const auto &lay = layout(id);
            const auto &fields = lay.fields;

            std::vector<string> fieldEntries;
            fieldEntries.reserve(fields.size());
            u32 curOffset = 0u;
            for (const auto &f : fields) {
                const u32 slotBytes = irBytes(fieldType(f));
                const u32 elemBytes = f.dimensions ? irBytes(scalarType(f.type)) : slotBytes;

                string jsonName = f.name;
                u32 fflags = f.dimensions ? edk::reflect::Raw(edk::reflect::FieldFlags::IsArray) : 0u;
                if (input.extendedAttributes) {
                    for (const auto *ea : input.extendedAttributes->FindForTarget(f.id, id)) {
                        if (edk::attrs::matches_attr_name("JSON名", "json_name", ea->name)) {
                            const string cleaned = stripAttrQuotes(ea->value);
                            if (!cleaned.empty()) jsonName = cleaned;
                        } else if (edk::attrs::matches_attr_name("忽略JSON", "json_ignore", ea->name)) {
                            if (edk::attrs::parse_bool_attr_value(ea->value, true))
                                fflags |= edk::reflect::Raw(edk::reflect::FieldFlags::IgnoreJson);
                        } else if (edk::attrs::matches_attr_name("空值省略", "json_omitempty", ea->name)) {
                            if (edk::attrs::parse_bool_attr_value(ea->value, true))
                                fflags |= edk::reflect::Raw(edk::reflect::FieldFlags::OmitEmpty);
                        } else if (edk::attrs::matches_attr_name("必填", "required", ea->name)) {
                            if (edk::attrs::parse_bool_attr_value(ea->value, true))
                                fflags |= edk::reflect::Raw(edk::reflect::FieldFlags::Required);
                        } else if (edk::attrs::matches_attr_name("只读", "readonly", ea->name)) {
                            if (edk::attrs::parse_bool_attr_value(ea->value, true))
                                fflags |= edk::reflect::Raw(edk::reflect::FieldFlags::ReadOnly);
                        }
                    }
                }
                const auto [fAttrsSym, fAttrsCnt] = emitAttrKvArray(f.id, id);

                const string fNameSym = emitUtf8Str(f.name);
                const string jNameSym = (jsonName == f.name) ? fNameSym : emitUtf8Str(jsonName);
                const string subDescSym = (edk::ids::KindByte(f.type) == 0x41u)
                    ? ("@" + recordOp("struct_desc", f.type)) : string("null");
                const u8 kind = reflectTypeKind(f.type);
                const u8 dims = f.dimensions;

                fieldEntries.push_back(std::format(
                    "%EasyFieldDesc {{ ptr {}, ptr {}, ptr {}, i32 {}, i32 {}, i32 {}, i8 {}, i8 {}, i16 0, ptr {}, i32 {}, i32 0 }}",
                    fNameSym, jNameSym, subDescSym,
                    static_cast<i32>(curOffset), static_cast<i32>(elemBytes), static_cast<i32>(fflags),
                    static_cast<unsigned>(kind), static_cast<unsigned>(dims),
                    fAttrsSym, fAttrsCnt));
                curOffset += slotBytes;
            }
            const u32 byteSize = curOffset == 0u ? 4u : curOffset;
            string fieldsRef = "null";
            if (!fieldEntries.empty()) {
                fieldsRef = "@" + recordOp("struct_fields", id);
                out << fieldsRef << " = private constant [" << fieldEntries.size() << " x %EasyFieldDesc] [\n";
                for (size_t i = 0; i < fieldEntries.size(); ++i)
                    out << (i ? ",\n  " : "  ") << fieldEntries[i];
                out << "\n], align " << ptrAlign << "\n";
            }
            out << "@" << recordOp("struct_desc", id) << " = private constant %EasyStructDesc { "
                << "ptr " << dtNameSym
                << ", ptr " << fieldsRef
                << ", ptr @" << recordOp("new", id)
                << ", ptr @" << recordOp("release", id)
                << ", i32 " << edk::reflect::kReflectAbiVersion
                << ", i32 " << descSize
                << ", i32 " << static_cast<i32>(id)
                << ", i32 " << byteSize
                << ", i32 " << fieldEntries.size()
                << ", i32 0"
                << ", ptr " << dtAttrsSym
                << ", i32 " << dtAttrsCnt
                << ", i32 " << fieldSize
                << " }, align " << ptrAlign << "\n";
        }
        return out.str();
    }
    string vtable(u32 id) {
        const auto &entries = classes.Find(id)->methods;
        std::ostringstream out;
        out << "@" << recordOp("vtable", id) << " = internal constant [" << entries.size() + 2
            << " x ptr] [ptr @" << recordOp("destroy", id) << ", ptr @" << recordOp("clone", id);
        for (const auto &entry : entries) {
            if (std::ranges::find(methods, entry.handlerId) == methods.end()) {
                out << ", ptr null";
                continue;
            }
            requireMethod(entry.handlerId);
            out << ", ptr @" << scalarName(entry.handlerId);
            if (rawAnyParameters(*model.FindHandler(entry.handlerId))) out << "_dispatch";
        }
        out << "], align 4\n";
        return out.str();
    }
    string emit(u32 id) {
        const auto &[fields, header] = layout(id);
        std::ostringstream out;
        const auto rec = recordName(id), table = "@" + recordOp("vtable", id);
        definitions << rec << " = type <{";
        if (header) definitions << "ptr";
        for (size_t i = 0; i < fields.size(); ++i) {
            auto &f = fields[i];
            if (f.dimensions) requireArray(f.type, f.arrayBounds);
            definitions << (header || i ? ", " : "") << fieldType(f);
            if (recordType(f.type)) require(f.type);
        }
        if (isCoreComObject(id)) definitions << "ptr, ptr"; // IUnknown and the cached interface metadata
        else if (isCoreVariant(id)) definitions << (target.is64Bit() ? "i64, ptr, ptr, i64" : "i64, ptr, ptr"); // VariantStorage: 16B x86 / 32B x64
        else if (!header && fields.empty()) definitions << "i32";
        definitions << "}>\n";
        if (header) {
            deferredVtables.push_back(id);
        }
        for (auto op : {"new", "destroy", "clone"}) {
            const bool init = std::string_view(op) == "new", clone = std::string_view(op) == "clone";
            out << "define internal " << (clone ? "ptr" : "void") << " @" << recordOp(op, id)
                << (init ? "(ptr %slot)" : clone ? "(ptr %source)" : "(ptr %object)") << " {\n";
            Writer w;
            if (init || clone) {
                auto end = w.value("getelementptr " + rec + ", ptr null, i32 1");
                auto bytes = w.value("ptrtoint ptr " + end + " to i32");
                w.line("%object = call ptr @krnl_MMalloc(i32 " + bytes + ")");
                if (clone)
                    w.line("call void @llvm.memcpy.p0.p0.i32(ptr %object, ptr %source, i32 " + bytes + ", i1 false)");
                else {
                    w.line("store ptr %object, ptr %slot, align 1");
                    w.line("call void @llvm.memset.p0.i32(ptr %object, i8 0, i32 " + bytes + ", i1 false)");
                    if (header) w.line("store ptr " + table + ", ptr %object, align 1");
                }
            }
            auto lifecycle = [&](std::vector<u32> chain) {
                if (chain.empty()) return;
                // The native call passes a private slot containing this object.
                const auto self = w.value("alloca ptr, align 4");
                w.line("store ptr %object, ptr " + self + ", align 1");
                for (auto method : chain) {
                    requireMethod(method);
                    w.line(string("call ") + userCallingConvention() + "void @" + scalarName(method) + "(ptr " + self + ")");
                }
            };
            if (header && !init && !clone) lifecycle(classes.DestructorChain(id));
            const auto *sdk = sdkTypeInfo(id);
            const bool handled = sdk && sdkLifetime(w, id, init ? abi::CommandState::ObjectConstruct :
                clone ? abi::CommandState::ObjectCopy : abi::CommandState::ObjectFree, clone);
            for (size_t i = 0; !handled && i < fields.size(); ++i) {
                const u32 type = fields[i].type;
                if (sdk && init && !fields[i].dimensions && abi::HasFlag(sdk->m_pElementBegin[i].m_dwState, abi::ElementState::HasDefaultValue)) {
                    const auto number = sdk->m_pElementBegin[i].m_nDefault;
                    const string ty = scalarType(type);
                    const auto cell = w.value("getelementptr " + rec + ", ptr %object, i32 0, i32 " + to_string(i));
                    string value = to_string(number);
                    if (type == abi::sdt_bool) value = number ? "1" : "0";
                    if (type == abi::sdt_int64) value = to_string(u32(number));
                    if (type == abi::sdt_text && number) {
                        const auto index = literals.size();
                        const u32 lib = (id & ~0x20000000u) >> 16;
                        const auto utf8 = text::DecodeLibraryText(
                            reinterpret_cast<const char *>(uintptr_t(u32(number))),
                            libraries[lib - 1]->m_nLanguage);
                        literals.emplace_back(type, text::EncodeFromUtf8(utf8, input.runtimeCharset));
                        value = w.value("call ptr @easy_copy(ptr @easy_literal_" + to_string(index) + ", i1 false)");
                    } else if (ty == "ptr") {
                        if (number) throw Incomplete{};
                        value = "null";
                    } else if (ty == "float" || ty == "double") value = w.value("sitofp i32 " + value + " to " + ty);
                    w.line("store " + ty + " " + value + ", ptr " + cell + ", align 1");
                    continue;
                }
                const bool str = type == abi::sdt_text || type == abi::sdt_bin;
                if (!fields[i].dimensions && !recordType(type) && !str) continue;
                auto field = w.value("getelementptr " + rec + ", ptr %object, i32 0, i32 " + to_string(i + header));
                if (fields[i].dimensions) {
                    if (clone) {
                        auto copy = w.value("call ptr @" + recordOp("copy_array", type) + "(ptr " + field + ")");
                        w.line("store ptr " + copy + ", ptr " + field + ", align 1");
                    } else {
                        const auto callee = init ? arrayInit(type, fields[i].arrayBounds) : recordOp("release_array", type);
                        w.line("call void @" + callee + "(ptr " + field + ")");
                    }
                } else if (clone) {
                    auto value = w.value("load ptr, ptr " + field + ", align 1");
                    auto duplicate = w.value(str ? "call ptr @easy_copy(ptr " + value + ", i1 " + (type == abi::sdt_bin ? "true)" : "false)") :
                                             "call ptr @" + recordOp("copy", type) + "(ptr " + value + ")");
                    w.line("store ptr " + duplicate + ", ptr " + field + ", align 1");
                } else if (!str)
                    w.line("call void @" + recordOp(init ? "new" : "release", type) + "(ptr " + field + ")");
                else if (!init)
                    w.line("call void @krnl_MFree(ptr " + w.value("load ptr, ptr " + field + ", align 1") + ")");
            }
            if (header && init) lifecycle(classes.ConstructorChain(id));
            w.line(clone ? "ret ptr %object" : "ret void");
            out << w.out.str() << "}\n";
        }
        for (bool copy : {false, true}) {
            out << "define internal " << (copy ? "ptr" : "void") << " @" << recordOp(copy ? "copy" : "release", id)
                << (copy ? "(ptr %object) {\n" : "(ptr %slot) {\n  %object = load ptr, ptr %slot, align 1\n");
            out << "  %empty = icmp eq ptr %object, null\n"
                   "  br i1 %empty, label %none, label %live\nnone:\n  ret " << (copy ? "ptr null" : "void") << "\nlive:\n";
            const string result = copy ? "ptr" : "void";
            Writer w;
            string callee = "@" + recordOp(copy ? "clone" : "destroy", id);
            if (header) {
                auto vt = w.value("load ptr, ptr %object, align 1");
                auto at = w.value("getelementptr ptr, ptr " + vt + ", i32 " + to_string(copy ? 1 : 0));
                callee = w.value("load ptr, ptr " + at + ", align 1");
            }
            auto call = "call " + result + " " + callee + "(ptr %object)";
            if (copy) w.line("ret ptr " + w.value(call));
            else {
                w.line(call);
                w.line("call void @krnl_MFree(ptr %object)");
                w.line("store ptr null, ptr %slot, align 1");
                w.line("ret void");
            }
            out << w.out.str() << "}\n";
        }
        if (canAssignInPlace(id)) {
            if (isCoreVariant(id)) {
                const auto slot = (id >> 16) - 1, index = (id & 0xffff) - 1;
                auto &sdkLib = *libraries[slot];
                const auto &desc = sdkLib.m_pDataType[index];
                int copyCmd = -1;
                for (int i = 0; i < desc.m_nCmdCount; ++i) {
                    const auto cmd = desc.m_pnCmdsIndex[i];
                    if (cmd >= 0 && cmd < sdkLib.m_nCmdCount &&
                        abi::HasFlag(sdkLib.m_pBeginCmdInfo[cmd].m_wState, abi::CommandState::ObjectCopy)) {
                        copyCmd = cmd;
                        break;
                    }
                }
                if (copyCmd >= 0) {
                    string copySym;
                    if (!isDynamicLink()) {
                        copySym = "\"" + llvmBytes(symbols[slot][copyCmd]) + "\"";
                        commands.insert(copySym);
                    }
                    usedCommands.emplace(slot, copyCmd);
                    out << "define internal void @" << recordOp("assign", id) << "(ptr %slot, ptr %source) {\nentry:\n"
                        << "  %args = alloca [2 x %MDATA_INF], align " << stackAlign() << "\n"
                        << "  %ret = alloca %MDATA_INF, align " << stackAlign() << "\n"
                        << "  %object = load ptr, ptr %slot, align 1\n"
                        << "  %same = icmp eq ptr %object, %source\n"
                        << "  br i1 %same, label %done, label %check_null\ncheck_null:\n"
                        << "  %d_nil = icmp eq ptr %object, null\n"
                        << "  %s_nil = icmp eq ptr %source, null\n"
                        << "  %any_nil = or i1 %d_nil, %s_nil\n"
                        << "  br i1 %any_nil, label %fallback, label %inplace\nfallback:\n"
                        << "  %copied = call ptr @" << recordOp("copy", id) << "(ptr %source)\n"
                        << "  call void @" << recordOp("release", id) << "(ptr %slot)\n"
                        << "  store ptr %copied, ptr %slot, align 1\n"
                        << "  ret void\ninplace:\n"
                        << "  call void @" << recordOp("destroy", id) << "(ptr %object)\n"
                        << "  store %MDATA_INF zeroinitializer, ptr %args, align 1\n"
                        << "  store ptr %object, ptr %args, align 1\n"
                        << "  %tag0 = getelementptr %MDATA_INF, ptr %args, i32 0, i32 1\n"
                        << "  store i32 " << id << ", ptr %tag0, align 1\n"
                        << "  %arg1 = getelementptr %MDATA_INF, ptr %args, i32 1\n"
                        << "  store %MDATA_INF zeroinitializer, ptr %arg1, align 1\n"
                        << "  store ptr %source, ptr %arg1, align 1\n"
                        << "  %tag1 = getelementptr %MDATA_INF, ptr %arg1, i32 0, i32 1\n"
                        << "  store i32 " << id << ", ptr %tag1, align 1\n";
                    if (isDynamicLink()) {
                        out << std::format("  call void @easy_dyn_call_lib_cmd(i32 {}, i32 {}, ptr %ret, i32 2, ptr %args)\n",
                                           slot, copyCmd);
                    } else {
                        out << "  call void @" << copySym << "(ptr %ret, i32 2, ptr %args)\n";
                    }
                    out << "  br label %done\ndone:\n  ret void\n}\n";
                }
            } else {
            out << "define internal void @" << recordOp("assign", id) << "(ptr %slot, ptr %source) {\nentry:\n"
                << "  %dst = load ptr, ptr %slot, align 1\n"
                << "  %same = icmp eq ptr %dst, %source\n"
                << "  br i1 %same, label %done, label %check_null\ncheck_null:\n"
                << "  %d_nil = icmp eq ptr %dst, null\n"
                << "  %s_nil = icmp eq ptr %source, null\n"
                << "  %any_nil = or i1 %d_nil, %s_nil\n"
                << "  br i1 %any_nil, label %fallback, label %" << (header ? "check_vt" : "inplace") << "\n";
            if (header) {
                out << "check_vt:\n"
                    << "  %dvt = load ptr, ptr %dst, align 1\n"
                    << "  %svt = load ptr, ptr %source, align 1\n"
                    << "  %d_ok = icmp eq ptr %dvt, " << table << "\n"
                    << "  %s_ok = icmp eq ptr %svt, " << table << "\n"
                    << "  %vt_ok = and i1 %d_ok, %s_ok\n"
                    << "  br i1 %vt_ok, label %inplace, label %fallback\n";
            }
            out << "fallback:\n"
                << "  %copied = call ptr @" << recordOp("copy", id) << "(ptr %source)\n"
                << "  call void @" << recordOp("release", id) << "(ptr %slot)\n"
                << "  store ptr %copied, ptr %slot, align 1\n"
                << "  ret void\ninplace:\n";
            Writer w;
            for (size_t i = 0; i < fields.size(); ++i) {
                const u32 type = fields[i].type;
                auto df = w.value("getelementptr " + rec + ", ptr %dst, i32 0, i32 " + to_string(i + header));
                auto sf = w.value("getelementptr " + rec + ", ptr %source, i32 0, i32 " + to_string(i + header));
                if (fields[i].dimensions) {
                    auto acopy = w.value("call ptr @" + recordOp("copy_array", type) + "(ptr " + sf + ")");
                    w.line("call void @" + recordOp("release_array", type) + "(ptr " + df + ")");
                    w.line("store ptr " + acopy + ", ptr " + df + ", align 1");
                } else if (type == abi::sdt_text || type == abi::sdt_bin) {
                    auto sv = w.value("load ptr, ptr " + sf + ", align 1");
                    w.line("call void @easy_assign_copy(ptr " + df + ", ptr " + sv + ", i1 " +
                           (type == abi::sdt_bin ? "true)" : "false)"));
                } else if (recordType(type)) {
                    auto sv = w.value("load ptr, ptr " + sf + ", align 1");
                    if (canAssignInPlace(type)) {
                        w.line("call void @" + recordOp("assign", type) + "(ptr " + df + ", ptr " + sv + ")");
                    } else {
                        auto rcopy = w.value("call ptr @" + recordOp("copy", type) + "(ptr " + sv + ")");
                        w.line("call void @" + recordOp("release", type) + "(ptr " + df + ")");
                        w.line("store ptr " + rcopy + ", ptr " + df + ", align 1");
                    }
                } else {
                    const string ty = scalarType(type);
                    auto sv = w.value("load " + ty + ", ptr " + sf + ", align 1");
                    w.line("store " + ty + " " + sv + ", ptr " + df + ", align 1");
                }
            }
            w.line("br label %done");
            out << w.out.str() << "done:\n  ret void\n}\n";
            }
        }
        return out.str();
    }
    bool canAssignInPlace(u32 id) {
        if (isCoreVariant(id)) {
            return hasSdkLifetime(id, abi::CommandState::ObjectFree) &&
                   hasSdkLifetime(id, abi::CommandState::ObjectCopy);
        }
        if (sdkTypeInfo(id) || isCoreComObject(id))
            return false;
        const auto &[fields, header] = layout(id);
        if (header && !classes.DestructorChain(id).empty())
            return false;
        for (const auto &f : fields) {
            if (f.type == abi::sdt_all)
                return false;
        }
        return true;
    }
};
