    // A statement SDK argument is evaluated by the library, potentially once per
    // record. Keep addresses of the caller's live slots in a per-invocation frame.
    void statementArgument(const Argument &expression, const string &dest) {
        const auto id = statementBodies.size();
        statementBodies.emplace_back();
        const auto name = "@easy_statement_" + to_string(id);
        ScalarMethod body{{libraries, target}, model, method, lib, symbols, literals, usedCommands, units,
                          dllIds, staticLibraryLists, externalDeclarations, input, rows, checkBounds, globals, records, statementBodies, addressConstants, nullptr};
        body.statementThunk = true;
        const auto frame = "%" + fresh("statement_frame");
        size_t slots = 0;
        auto capture = [&](const string &type, const string &outer, const string &inner) {
            const auto index = ", i32 " + to_string(slots++);
            auto to = w.value("getelementptr ptr, ptr " + frame + index);
            w.line("store " + type + " " + outer + ", ptr " + to + ", align 1");
            auto from = body.w.value("getelementptr ptr, ptr %frame" + index);
            body.w.line(inner + " = load " + type + ", ptr " + from + ", align 1");
        };
        auto visit = [&](const auto &self, const Argument &arg) -> void {
            if (arg.kind == Argument::Kind::Variable && !body.locals.contains(arg.id)) {
                auto it = locals.find(arg.id);
                if (it != locals.end()) {
                    auto slot = it->second;
                    const auto inner = "%capture" + to_string(arg.id);
                    capture("ptr", slot.ptr, inner);
                    slot.ptr = inner;
                    body.locals.emplace(arg.id, slot);
                    auto param = std::ranges::find(method.argumentVariables, arg.id, &program::Variable::id);
                    if (param != method.argumentVariables.end() && (param->flags & 4)) {
                        auto flag = "%present" + to_string(arg.id);
                        capture("i32", flag, flag);
                    }
                }
            }
            for (const auto *list : {&arg.receiver, &arg.args, &arg.accessors})
                for (const auto &child : *list) self(self, child);
        };
        visit(visit, expression);
        if (edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class)
            capture("ptr", "%self", "%self");
        if (searchesDirectory) {
            capture("ptr", "%directory_search", "%directory_search");
            body.searchesDirectory = true;
        }
        if (slots != 0)
            entry << "  " << frame << " = alloca ptr, i32 " << slots << "\n";

        auto value = body.expr(expression);
        if ((value.type & 0xc0000000u) != 0x80000000u) throw Incomplete{};
        if (ownedType(value.type) || value.type == abi::sdt_all) value.ir = body.copyValue(value);
        auto result = value.type == abi::sdt_all ? value : body.box(value);
        auto word = [&](int i) {
            return body.w.value("extractvalue %easy_any " + result.ir + ", " + to_string(i));
        };
        const auto low = word(0), high = word(1), tag = word(2);
        if (value.type == abi::sdt_all) {
            auto kind = body.w.value("and i32 " + tag + ", -1073741824");
            auto ok = body.w.value("icmp eq i32 " + kind + ", -2147483648");
            auto valid = body.fresh("basic"), bad = body.fresh("invalid");
            body.w.line("br i1 " + ok + ", label %" + valid + ", label %" + bad);
            body.label(bad);
            if (records.hostBoundary) body.trackAnyTemporary(value.ir);
            body.reportRuntimeError(7, body.runtimeOffset);
            if (records.hostBoundary) body.anyTemporaries.pop_back();
            body.label(valid);
        }
        body.freeTemporaries();
        auto lo64 = body.w.value("zext i32 " + low + " to i64");
        auto hi64 = body.w.value("zext i32 " + high + " to i64");
        auto shifted = body.w.value("shl i64 " + hi64 + ", 32");
        auto bits = body.w.value("or i64 " + shifted + ", " + lo64);
        body.w.line("store i32 " + tag + ", ptr %type");
        body.w.line("ret i64 " + bits);
        statementBodies[id] = "define internal i64 " + name + "(ptr %frame, ptr %type) {\nentry:\n" +
                              body.entry.str() + (body.rounded ? "  %rounded = alloca double, align 8\n" : "") +
                              body.w.out.str() + "}\n";
        commands.insert(body.commands.begin(), body.commands.end());
        w.line("store ptr " + name + ", ptr " + dest + ", align 1");
        auto context = w.value("getelementptr ptr, ptr " + dest + ", i32 1");
        w.line("store ptr " + (slots ? frame : "null") + ", ptr " + context + ", align 1");
        auto type = w.value("getelementptr %MDATA_INF, ptr " + dest + ", i32 0, i32 1");
        w.line("store i32 " + to_string(abi::sdt_statement) + ", ptr " + type + ", align 1");
    }
