// ScalarMethod slice: boundary literals, labels/temps, box/unbox, casts,
// UnitProperty read/write, and MDATA_INF scalar load/store.
    edk::attrs::BoundaryEncoding resolveHandlerBoundaryEncoding() const {
        if (!target.usesBoundaryTranscode() || !input.extendedAttributes)
            return edk::attrs::BoundaryEncoding::Utf8;
        auto checkScope = [&](u32 ownerId) -> std::optional<edk::attrs::BoundaryEncoding> {
            for (const auto *ea : input.extendedAttributes->FindForTarget(method.id, ownerId)) {
                if (ea->targetKind != eobjparse::sections::AttrTargetKind::Handler)
                    continue;
                if (edk::attrs::matches_attr_name("边界编码", "boundary_encoding", ea->name)) {
                    if (auto enc = edk::attrs::try_parse_boundary_encoding(
                            ea->value, edk::attrs::BoundaryEncoding::Utf8))
                        return *enc;
                }
            }
            return std::nullopt;
        };
        if (auto v = checkScope(0u)) return *v;
        if (auto v = checkScope(method.assembly)) return *v;
        return edk::attrs::BoundaryEncoding::Utf8;
    }

    ScalarValue emitEncodedTextLiteral(const string &utf8, edk::attrs::BoundaryEncoding enc) {
        if (enc == edk::attrs::BoundaryEncoding::Gbk) {
            const auto id = literals.size();
            literals.emplace_back(abi::sdt_text, text::Utf8ToGbk(utf8));
            return {abi::sdt_text, "@easy_literal_" + to_string(id)};
        }
        if (enc == edk::attrs::BoundaryEncoding::Utf16) {
            const std::wstring wide = text::Utf8ToWide(utf8);
            string raw;
            raw.reserve(wide.size() * 2u);
            for (wchar_t ch : wide) {
                const u16 u = static_cast<u16>(ch);
                raw.push_back(static_cast<char>(u & 0xFFu));
                raw.push_back(static_cast<char>((u >> 8) & 0xFFu));
            }
            const auto id = literals.size();
            literals.emplace_back(0x80000014u, std::move(raw));
            return {abi::sdt_text, "@easy_literal_" + to_string(id)};
        }
        if (enc == edk::attrs::BoundaryEncoding::Ansi) {
            const bool pureAscii = std::ranges::all_of(utf8, [](char ch) {
                return static_cast<unsigned char>(ch) < 0x80u;
            });
            const auto id = literals.size();
            literals.emplace_back(abi::sdt_text, utf8);
            const string litSym = "@easy_literal_" + to_string(id);
            if (pureAscii)
                return {abi::sdt_text, litSym};
            records.usedBoundaryEncoding = true;
            auto conv = w.value("call ptr @easy_dll_utf8_to_cp(ptr " + litSym + ", i32 0, i32 0)");
            temporaries.push_back(conv);
            return {abi::sdt_text, conv};
        }
        const auto id = literals.size();
        literals.emplace_back(abi::sdt_text, text::EncodeFromUtf8(utf8, input.runtimeCharset));
        return {abi::sdt_text, "@easy_literal_" + to_string(id)};
    }

    void trackAnyTemporary(const string &anyIr) {
        auto slot = "%" + fresh("any_tmp");
        entry << "  " << slot << " = alloca %easy_any, align 4\n";
        w.line("store %easy_any " + anyIr + ", ptr " + slot + ", align 1");
        anyTemporaries.push_back({slot, anyIr});
    }

    void label(const string &s, bool reachable = true) {
        block = s;
        blockReachable = reachable;
        w.out << s << ":\n";
    }
    string fresh(const char *name) { return name + to_string(w.next++); }
    u16 coreReserved(u32 cmd) const {
        if (cmd < static_cast<u32>(lib.m_nCmdCount) && lib.m_pBeginCmdInfo[cmd].m_wReserved != 0)
            return lib.m_pBeginCmdInfo[cmd].m_wReserved;
        if (const auto *builtin = command::FindBuiltinCommand(0, cmd))
            return builtin->reserved;
        return 0;
    }
    template <class Call> bool keyword(const Call &a, ReservedCode code) const {
        return a.library == 0 && coreReserved(a.command) == static_cast<u16>(code);
    }
    string binary64(const string &value) {
        // Materialize native FSTP qword boundaries even on SSE-less x86.
        rounded = true;
        w.line(string("store volatile double ") + value + ", ptr %rounded, align " + stackAlign());
        return w.value(string("load volatile double, ptr %rounded, align ") + stackAlign());
    }
    ScalarValue box(ScalarValue v) {
        const string source = scalarType(v.type);
        if (!v.type) throw Incomplete{};
        if (recordType(v.type)) records.require(v.type);
        string bits = v.ir;
        if (source == "ptr") bits = w.value("ptrtoint ptr " + bits + " to i64");
        else if (source == "double") bits = w.value("bitcast double " + bits + " to i64");
        else if (source == "float") {
            bits = w.value("bitcast float " + bits + " to i32");
            bits = w.value("zext i32 " + bits + " to i64");
        } else if (source != "i64") bits = w.value("zext " + source + " " + bits + " to i64");
        auto low = w.value("trunc i64 " + bits + " to i32");
        auto high = w.value("trunc i64 " + w.value("lshr i64 " + bits + ", 32") + " to i32");
        auto a = w.value("insertvalue %easy_any zeroinitializer, i32 " + low + ", 0");
        a = w.value("insertvalue %easy_any " + a + ", i32 " + high + ", 1");
        return {static_cast<u32>(abi::sdt_all), w.value("insertvalue %easy_any " + a + ", i32 " + to_string(v.type) + ", 2")};
    }
    ScalarValue unbox(const ScalarValue &v, u32 type) {
        const string ir = scalarType(type);
        if (!type) throw Incomplete{};
        if (recordType(type)) records.require(type);
        auto slot = "%" + fresh("variant");
        entry << "  " << slot << " = alloca %easy_any, align 4\n";
        w.line("store %easy_any " + v.ir + ", ptr " + slot + ", align 1");
        auto tag = w.value("extractvalue %easy_any " + v.ir + ", 2");
        const auto bad = fresh("type_error"), done = fresh("converted");
        const bool numeric = ir != "ptr" && type != abi::sdt_bool && type != abi::sdt_date_time && !windowUnitType(type);
        const std::vector<u32> allowed = numeric ?
            std::vector<u32>{u32(abi::sdt_byte), u32(abi::sdt_short), u32(abi::sdt_int), u32(abi::sdt_int64),
                             u32(abi::sdt_float), u32(abi::sdt_double), abi::sdt_uint16, abi::sdt_uint32, abi::sdt_uint64, platformInt, platformUInt} :
            std::vector<u32>{type};
        w.line("switch i32 " + tag + ", label %" + bad + " [");
        std::vector<string> labels;
        for (auto from : allowed) {
            labels.push_back(fresh("variant_case"));
            w.line("  i32 " + to_string(from) + ", label %" + labels.back());
        }
        w.line("]");
        string inputs;
        for (size_t i = 0; i < allowed.size(); ++i) {
            label(labels[i]);
            const auto from = allowed[i];
            auto value = w.value("load " + string(scalarType(from)) + ", ptr " + slot + ", align 1");
            auto converted = cast({from, value}, type);
            if (!inputs.empty()) inputs += ", ";
            inputs += "[ " + converted.ir + ", %" + block + " ]";
            w.line("br label %" + done);
        }
        label(bad);
        reportRuntimeError(numeric ? 2 : 5, runtimeOffset);
        label(done);
        return {type, w.value("phi " + ir + " " + inputs)};
    }
    struct IntegerRange { unsigned bits; bool isUnsigned; };
    IntegerRange integerRange(u32 type) const {
        switch (type) {
        case abi::sdt_byte: return {8,true};
        case abi::sdt_short: return {16,false};
        case abi::sdt_uint16: return {16,true};
        case abi::sdt_int: return {32,false};
        case abi::sdt_uint32: return {32,true};
        case abi::sdt_int64: return {64,false};
        case abi::sdt_uint64: return {64,true};
        case platformInt: return {target.is64Bit() ? 64u : 32u,false};
        case platformUInt: return {target.is64Bit() ? 64u : 32u,true};
        default: return {0,false};
        }
    }
    static bool fitsIntegerLiteral(const string &value, IntegerRange dst) {
        const auto *end = value.data() + value.size();
        if (value.starts_with('-')) {
            if (dst.isUnsigned) return false;
            int64_t n;
            auto [ptr, ec] = std::from_chars(value.data(),end,n);
            return ec == std::errc{} && ptr == end &&
                   (dst.bits == 64 || n >= -(int64_t{1} << (dst.bits - 1)));
        }
        u64 n;
        auto [ptr, ec] = std::from_chars(value.data(),end,n);
        const auto valueBits = dst.bits - !dst.isUnsigned;
        return ec == std::errc{} && ptr == end && (valueBits == 64 || n < (u64{1} << valueBits));
    }
    void integerWarning(u32 from, u32 to, u32 offset, std::string_view detail) {
        const auto *loc = program::ResolveHandlerStatementLocation(method.id, offset, runtimeHooks, input.sourceMap);
        auto message = loc
            ? std::format("!!! 警告：{}“{}”与“{}” (子程序 {}，{})",
                          detail, program::BuiltinTypeName(from), program::BuiltinTypeName(to), method.name, loc->format())
            : std::format("!!! 警告：{}“{}”与“{}” (子程序 {}，0x{:08X} +0x{:X})",
                          detail, program::BuiltinTypeName(from), program::BuiltinTypeName(to), method.name, method.id, offset);
        if (std::ranges::find(records.warnings,message) == records.warnings.end())
            records.warnings.push_back(std::move(message));
    }
    static bool fitsDoubleLiteral(const string &value, IntegerRange dst, double &decoded) {
        if (value.size() != 18u || !value.starts_with("0x")) return true;
        u64 bits = 0;
        const auto *begin = value.data() + 2;
        const auto *end = value.data() + value.size();
        auto [ptr, ec] = std::from_chars(begin, end, bits, 16);
        if (ec != std::errc{} || ptr != end) return true;
        decoded = std::bit_cast<double>(bits);
        if (!std::isfinite(decoded)) return false;
        const double tv = std::trunc(decoded);
        if (dst.isUnsigned)
            return tv >= 0.0 && tv < std::ldexp(1.0, static_cast<int>(dst.bits));
        const double limit = std::ldexp(1.0, static_cast<int>(dst.bits) - 1);
        return tv >= -limit && tv < limit;
    }
    void literalOverflowWarning(u32 to, u32 offset) {
        const auto *loc = program::ResolveHandlerStatementLocation(method.id, offset, runtimeHooks, input.sourceMap);
        auto message = loc
            ? std::format("警告(D1012): 数值字面量超出“{}”表示范围，将发生溢出或截断。 (子程序 {}，{})",
                          program::BuiltinTypeName(to), method.name, loc->format())
            : std::format("警告(D1012): 数值字面量超出“{}”表示范围，将发生溢出或截断。 (子程序 {}，0x{:08X} +0x{:X})",
                          program::BuiltinTypeName(to), method.name, method.id, offset);
        if (std::ranges::find(records.warnings, message) == records.warnings.end())
            records.warnings.push_back(std::move(message));
    }
    ScalarValue implicitIntegerCast(ScalarValue value, u32 type, u32 offset) {
        const auto from = integerRange(value.type), to = integerRange(type);
        if (from.bits && to.bits && !fitsIntegerLiteral(value.ir,to)) {
            if (from.bits > to.bits)
                integerWarning(value.type,type,offset,"隐式整数窄化可能丢失高位，涉及");
            else if (from.isUnsigned != to.isUnsigned && (!from.isUnsigned || from.bits == to.bits))
                integerWarning(value.type,type,offset,"隐式整数符号转换可能改变数值，涉及");
        } else if (value.type == abi::sdt_double && to.bits) {
            double decoded = 0.0;
            if (!fitsDoubleLiteral(value.ir, to, decoded))
                literalOverflowWarning(type, offset);
        }
        return cast(std::move(value),type);
    }
    ScalarValue cast(ScalarValue v, u32 type) {
        if (type == v.type) return v;
        if ((type == 0x10003 || isCoreMenu(type)) && windowUnitType(v.type)) return {type,v.ir};
        if (type != abi::sdt_all && v.type != abi::sdt_all && (windowUnitType(type) || windowUnitType(v.type)))
            throw Incomplete{};
        if (type == abi::sdt_all) return box(v);
        if (v.type == abi::sdt_all) return unbox(v, type);
        const string from = scalarType(v.type), to = scalarType(type);
        if (records.derives(v.type, type)) return {type, v.ir};
        if (v.type == abi::sdt_sub_ptr && (type == abi::sdt_int || type == platformInt || type == platformUInt))
            return {type, w.value("ptrtoint ptr " + v.ir + " to " + to)};
        if ((v.type == platformInt || v.type == platformUInt) && type == abi::sdt_sub_ptr)
            return {type, w.value("inttoptr " + from + " " + v.ir + " to ptr")};
        if (!v.type || !type || from == "ptr" || to == "ptr" || type == abi::sdt_bool || v.type == abi::sdt_bool) {
            // Keep the statement location while both concrete operand types are available.
            if (currentRow && v.type && type && program::IsBuiltinType(v.type) && program::IsBuiltinType(type))
                throw CompilationError({std::format(
                    "错误(10044): 不能将“{}”数据转换到“{}”数据。 {}",
                    program::BuiltinTypeName(v.type), program::BuiltinTypeName(type),
                    statementLocation(currentRow->offset))});
            throw Incomplete{};
        }
        const auto isUnsigned = [](u32 t) {
            return t == abi::sdt_byte || t == abi::sdt_uint16 || t == abi::sdt_uint32 || t == abi::sdt_uint64 || t == platformUInt;
        };
        if (from == to)
            return {type, v.ir, v.fitsI64};
        if (from == "float")
            return cast({static_cast<u32>(abi::sdt_double), w.value("fpext float " + v.ir + " to double")}, type);
        if (to == "float")
            return {type, w.value("fptrunc double " + cast(v, abi::sdt_double).ir + " to float")};
        if (to == "double") {
            auto f = w.value(string(isUnsigned(v.type) ? "uitofp " : "sitofp ") + from + " " + v.ir + " to double");
            return {type, from == "i64" ? binary64(f) : f, from != "i64"};
        }
        if (v.type == abi::sdt_double) {
            auto n = w.value("fptosi double " + v.ir + " to i64");
            if (!v.fitsI64) {
                auto lo = w.value("fcmp oge double " + v.ir + ", 0xC3E0000000000000");
                auto hi = w.value("fcmp olt double " + v.ir + ", 0x43E0000000000000");
                auto valid = w.value("and i1 " + lo + ", " + hi);
                n = w.value("select i1 " + valid + ", i64 " + n + ", i64 -9223372036854775808");
            }
            v = {static_cast<u32>(abi::sdt_int64), n};
        }
        if (type == v.type) return v;
        if ((type == 0x10003 || isCoreMenu(type)) && windowUnitType(v.type)) return {type,v.ir};
        if (type != abi::sdt_all && v.type != abi::sdt_all && (windowUnitType(type) || windowUnitType(v.type)))
            throw Incomplete{};
        const string integer = scalarType(v.type);
        if (integer == to)
            return {type, v.ir};
        const bool narrow = std::stoi(integer.substr(1)) > std::stoi(to.substr(1));
        return {type, w.value(string(narrow ? "trunc " : isUnsigned(v.type) ? "zext " : "sext ") +
                              integer + " " + v.ir + " to " + to)};
    }
    struct UnitProperty {
        u32 type;
        bool readOnly;
        const EncodedProgram::Unit *unit;
        const Argument *reference;
        size_t prefix;
        u32 index;
        int field;
        u16 library{};
        int getter = -1, setter = -1;
        bool isFont = false;

        Argument receiver() const {
            Argument object = *reference;
            object.accessors.resize(prefix);
            return object;
        }
    };
    // A non-window SDK object exposes its properties through hidden member commands.
    // The public index is the property ordinal, never the offset of an object field.
    void bindAccessors(UnitProperty &p, u32 owner, const abi::lib_data_type_info &type) const {
        p.library = u16(((owner & ~0x20000000u) >> 16) - 1);
        const auto &lib = *libraries[p.library];
        const auto *name = type.m_pPropertyBegin[p.index].m_szEgName;
        if (!name || !*name || !type.m_pnCmdsIndex || !lib.m_pBeginCmdInfo) throw Incomplete{};
        const auto getter = string("easy_get_") + name, setter = string("easy_set_") + name;
        for (int i = 0; i < type.m_nCmdCount; ++i) {
            const int index = type.m_pnCmdsIndex[i];
            if (index < 0 || index >= lib.m_nCmdCount) throw Incomplete{};
            const auto &cmd = lib.m_pBeginCmdInfo[index];
            if (cmd.m_shtCategory != -1 || !cmd.is_hidden() || !cmd.m_szEgName || cmd.returns_array()) continue;
            if (cmd.m_szEgName == getter && !cmd.m_nArgCount && cmd.m_dtRetValType == p.type)
                p.getter = index;
            if (cmd.m_szEgName == setter && cmd.m_nArgCount == 1 && cmd.m_pBeginArgInfo &&
                cmd.m_pBeginArgInfo->m_dtType == p.type && cmd.m_pBeginArgInfo->m_dwState == abi::ArgState::None &&
                !cmd.m_dtRetValType)
                p.setter = index;
        }
        if (p.getter < 0 || (!p.readOnly && p.setter < 0))
            throw std::runtime_error("支持库对象属性缺少匹配的读写方法");
    }
    bool hasSdkProperties(u32 owner) const {
        const auto *type = sdkTypeInfo(owner);
        return windowUnitType(owner) || (type && type->m_nPropertyCount > 0);
    }
    const EncodedProgram::Unit *unitReference(const Argument &a, size_t &next) const {
        if (a.kind != Argument::Kind::Variable) return nullptr;
        auto it = units.find(a.id);
        if (it == units.end()) return nullptr;
        if (a.id == it->second.form && !a.accessors.empty() && a.accessors[0].kind == Argument::Kind::Member) {
            auto child = units.find(a.accessors[0].id);
            if (child != units.end() && child->second.form == a.id) {
                ++next;
                return &child->second;
            }
        }
        return &it->second;
    }
    std::optional<UnitProperty> unitProperty(const Argument &a) const {
        size_t next = 0;
        const auto *unit = unitReference(a,next);
        if ((a.kind != Argument::Kind::Variable && a.kind != Argument::Kind::Call) || next == a.accessors.size()) return {};
        u32 owner = unit ? unit->type : 0;
        if (!unit) {
            // An SDK property can follow a call result, class field, record member or array subscript.
            for (; next < a.accessors.size(); ++next) {
                const auto &access = a.accessors[next];
                if (access.kind == Argument::Kind::Member && hasSdkProperties(access.owner)) {
                    owner = access.owner;
                    break;
                }
            }
            if (next == a.accessors.size()) {
                if (a.kind == Argument::Kind::Call) {
                    u32 retType = 0;
                    if (a.library == 0xfffe) {
                        if (const auto *h = model.FindHandler(a.command)) retType = h->resultType;
                    } else if (a.library < libraries.size() && libraries[a.library] &&
                               a.command < u32(libraries[a.library]->m_nCmdCount)) {
                        retType = sdkQualified(libraries[a.library]->m_pBeginCmdInfo[a.command].m_dtRetValType, a.library);
                    }
                    if (!hasSdkProperties(retType) || a.accessors[0].kind != Argument::Kind::Member) return {};
                    owner = retType;
                    next = 0;
                } else {
                    const auto &scope = locals.contains(a.id) ? locals : globals;
                    auto it = scope.find(a.id);
                    if (it == scope.end() || !hasSdkProperties(it->second.type)) return {};
                    owner = it->second.type;
                    next = 0;
                    while (next < a.accessors.size() && a.accessors[next].kind == Argument::Kind::Index) ++next;
                    if (next == a.accessors.size() || it->second.isArray() != bool(next)) return {};
                }
            }
        }
        const size_t prefix = next;
        const auto &member = a.accessors[next++];
        const auto *type = sdkTypeInfo(owner);
        if (!type || member.kind != Argument::Kind::Member || !member.id ||
            !type->m_pPropertyBegin || member.id > u32(type->m_nPropertyCount)) throw Incomplete{};
        const u32 index = member.id - 1;
        const auto &property = type->m_pPropertyBegin[index];
        const bool isFont = static_cast<abi::PropertyKind>(property.m_shtType) == abi::PropertyKind::Font;
        u32 valueType = propertyType(property.m_shtType);
        if (isFont)
            valueType = resolveFontType(valueType);
        int field = -1;
        if (next < a.accessors.size()) {
            const auto &sub = a.accessors[next++];
            const auto *font = sdkTypeInfo(valueType);
            if (!isFont ||
                !font || sub.kind != Argument::Kind::Member ||
                !sub.id || int(sub.id) > font->m_nElementCount || next != a.accessors.size()) throw Incomplete{};
            field = int(sub.id-1);
            valueType = sdkQualified(font->m_pElementBegin[field].m_dtType, ((valueType & ~0x20000000u) >> 16) - 1);
        }
        UnitProperty result{valueType, abi::HasFlag(property.m_wState, abi::PropertyState::ReadOnly), unit, &a, prefix, index, field};
        result.isFont = isFont;
        if (const u32 ownerLib = (owner & ~0x20000000u) >> 16; ownerLib != 0)
            result.library = u16(ownerLib - 1);
        if (!unit && !windowUnitType(owner)) bindAccessors(result, owner, *type);
        return result;
    }
    string propertyArgs(const UnitProperty &p) {
        if (p.unit)
            return std::format("i32 {}, i32 {}, i32 {}, i32 {}",p.unit->form,p.unit->unit,p.index,p.field);
        string pair;
        if (p.reference->kind == Argument::Kind::Call && p.prefix == 0) {
            auto base = expr(p.receiver());
            if (!windowUnitType(base.type)) throw Incomplete{};
            pair = base.ir;
        } else {
            auto cell = (p.reference->kind == Argument::Kind::Call)
                ? address(p.receiver())
                : accessChain(variableRoot(*p.reference), std::span(p.reference->accessors).first(p.prefix));
            if (!windowUnitType(cell.type) || cell.isArray()) throw Incomplete{};
            pair = w.value("load i64, ptr " + cell.ptr + ", align 1");
        }
        auto form = w.value("trunc i64 " + pair + " to i32");
        auto unit = w.value("trunc i64 " + w.value("lshr i64 " + pair + ", 32") + " to i32");
        return std::format("i32 {}, i32 {}, i32 {}, i32 {}",form,unit,p.index,p.field);
    }
    string currentFormName(u32 formId) const {
        if (input.resource) {
            for (const auto &f : input.resource->forms) {
                if (f.id == formId && !f.name.empty())
                    return f.name;
            }
        }
        return "当前窗口";
    }
    void warnImplicitRootProperty(const UnitProperty &p) {
        if (!p.unit || !p.reference || p.reference->kind != Argument::Kind::Variable) return;
        if (p.reference->id != p.unit->unit || p.reference->id == p.unit->form) return;
        if (input.systemInfo && input.systemInfo->target == eobjparse::sections::CompileTarget::UniversalApp) return;
        if (!input.resource) return;
        const auto *asmOwner = model.FindAssembly(method.assembly);
        const eobjparse::sections::Form *matchedForm = nullptr;
        for (const auto &f : input.resource->forms) {
            if (f.id == p.unit->form &&
                (f.record.assemblyId == method.assembly ||
                 (asmOwner && asmOwner->IsWindow() && asmOwner->owner == f.id))) {
                matchedForm = &f;
                break;
            }
        }
        if (!matchedForm || eobjparse::universal::is_form(*matchedForm) ||
            matchedForm->units.empty() || matchedForm->units.front().id != p.unit->unit)
            return;
        string propName;
        if (const auto *type = sdkTypeInfo(p.unit->type);
            type && type->m_pPropertyBegin && p.index < u32(type->m_nPropertyCount) &&
            p.library < libraries.size() && libraries[p.library]) {
            if (const char *raw = type->m_pPropertyBegin[p.index].m_szName; raw && *raw)
                propName = text::DecodeLibraryText(raw, libraries[p.library]->m_nLanguage);
        }
        if (propName.empty()) propName = "属性" + to_string(p.index + 1);
        const string formName = matchedForm->name.empty() ? string("当前窗口") : matchedForm->name;
        const auto warning = std::format(
            "警告(D1011): 省略窗口名隐式访问根窗口属性“{}”，建议指定明确窗口对象（如“{}.{}”）。 {}",
            propName, formName, propName, statementLocation(currentRow ? currentRow->offset : runtimeOffset));
        if (std::ranges::find(records.warnings, warning) == records.warnings.end())
            records.warnings.push_back(warning);
    }
    ScalarValue readProperty(const UnitProperty &p) {
        warnImplicitRootProperty(p);
        if (p.getter >= 0) {
            auto object = p.receiver();
            return sdk(p.library, p.getter, {}, {}, &object);
        }
        // krnl_MReadProperty already decodes LOGFONTA::lfFaceName to UTF-8 for PropertyKind::Font
        // (both whole-font sub_index=-1 and face-name sub_index=6); skip double-decoding here.
        const u32 libCp = (p.index >= 8 && !p.isFont) ? libraryTranscodeCp(p.library) : 0u;
        const string ty = scalarType(p.type);
        string value = w.value("call i64 @krnl_MReadProperty(" + propertyArgs(p) + ")");
        if (ty == "ptr") {
            value = w.value("inttoptr i64 " + value + " to ptr");
            if (libCp != 0u && p.type == abi::sdt_text) {
                records.usedBoundaryEncoding = true;
                auto utf8 = w.value("call ptr @easy_dll_cp_to_utf8(ptr " + value + ", i32 " + to_string(libCp) + ")");
                w.line("call void @easy_boundary_free_text(ptr " + value + ")");
                temporaries.push_back(utf8);
                return {p.type, utf8};
            }
            if (libCp != 0u && p.field == -1 && records.recordContainsText(p.type)) {
                records.requireTranscode(p.type);
                w.line("call void @" + recordOp("rec_transcode", p.type) + "(ptr " + value +
                       ", i32 " + to_string(libCp) + ", i1 true)");
            }
            if (ownedType(p.type)) temporaries.push_back(value);
        } else if (ty == "double") value = w.value("bitcast i64 " + value + " to double");
        else if (ty != "i64") value = w.value("trunc i64 " + value + " to " + ty);
        return {p.type,value};
    }
    void writeProperty(const UnitProperty &p, ScalarValue value) {
        warnImplicitRootProperty(p);
        if (p.readOnly) throw std::runtime_error("不能给只读属性赋值");
        if (p.setter >= 0) {
            auto object = p.receiver();
            sdk(p.library, p.setter, {Argument{}}, {}, &object, &value);
            return;
        }
        const u32 libCp = (p.index >= 8) ? libraryTranscodeCp(p.library) : 0u;
        value = cast(value,p.type);
        const string ty = scalarType(p.type);
        if (ty == "ptr") {
            if (libCp != 0u && p.type == abi::sdt_text) {
                records.usedBoundaryEncoding = true;
                auto nativeStr = w.value("call ptr @easy_dll_utf8_to_cp(ptr " + value.ir + ", i32 " + to_string(libCp) + ", i32 0)");
                w.line("call void @krnl_WritePropertyNative(" + propertyArgs(p) + ", ptr " + nativeStr + ", ptr null)");
                w.line("call void @easy_boundary_free_text(ptr " + nativeStr + ")");
                return;
            }
            if (libCp != 0u && p.field == -1 && records.recordContainsText(p.type)) {
                records.requireTranscode(p.type);
                auto nativeObj = w.value("call ptr @" + recordOp("copy", p.type) + "(ptr " + value.ir + ")");
                w.line("call void @" + recordOp("rec_transcode", p.type) + "(ptr " + nativeObj +
                       ", i32 " + to_string(libCp) + ", i1 false)");
                w.line("call void @krnl_WritePropertyNative(" + propertyArgs(p) + ", ptr " + nativeObj + ", ptr null)");
                auto tmpSlot = "%" + fresh("prop_rec_tmp");
                entry << "  " << tmpSlot << " = alloca ptr, align " << stackAlign() << "\n";
                w.line("store ptr " + nativeObj + ", ptr " + tmpSlot + ", align 1");
                w.line("call void @" + recordOp("release", p.type) + "(ptr " + tmpSlot + ")");
                return;
            }
            w.line("call void @krnl_WritePropertyNative(" + propertyArgs(p) + ", ptr " + value.ir + ", ptr null)");
            return;
        }
        string low = value.ir, high = "0";
        if (ty == "double" || ty == "i64") {
            auto bits = ty == "double" ? w.value("bitcast double " + low + " to i64") : low;
            low = w.value("trunc i64 " + bits + " to i32");
            high = w.value("trunc i64 " + w.value("lshr i64 " + bits + ", 32") + " to i32");
        } else if (ty != "i32") low = w.value("zext " + ty + " " + low + " to i32");
        w.line("call void @krnl_MWriteProperty(" + propertyArgs(p) + ", i32 " + low + ", i32 " + high + ")");
    }

    void storeScalarToMData(const string &dstMDataPtr, const ScalarValue &v) {
        w.line("store %MDATA_INF zeroinitializer, ptr " + dstMDataPtr + ", align 1");
        if (!v.type) return;
        if (v.type == abi::sdt_all) {
            w.line("call void @easy_store_any(ptr " + dstMDataPtr + ", %easy_any " + v.ir + ")");
            return;
        }
        const string irTy = scalarType(v.type);
        w.line("store " + irTy + " " + v.ir + ", ptr " + dstMDataPtr + ", align 1");
        auto tag = w.value("getelementptr %MDATA_INF, ptr " + dstMDataPtr + ", i32 0, i32 1");
        w.line("store i32 " + to_string(static_cast<int>(v.type)) + ", ptr " + tag + ", align 1");
    }

    ScalarValue loadScalarFromMData(const string &srcMDataPtr, u32 expectedType) {
        if (!expectedType) return {0, {}};
        if (expectedType == abi::sdt_all) {
            auto anyVal = w.value("call %easy_any @easy_load_any(ptr " + srcMDataPtr + ")");
            trackAnyTemporary(anyVal);
            return {u32(abi::sdt_all), anyVal};
        }
        const string irTy = scalarType(expectedType);
        auto v = w.value("load " + irTy + ", ptr " + srcMDataPtr + ", align 1");
        if (ownedType(expectedType)) temporaries.push_back(v);
        if (recordType(expectedType)) {
            records.require(expectedType);
            auto tmp = "%" + fresh("await_rec");
            entry << "  " << tmp << " = alloca ptr, align " << stackAlign() << "\n";
            w.line("store ptr " + v + ", ptr " + tmp + ", align 1");
            recordTemporaries.push_back({expectedType, tmp, v});
        }
        return {expectedType, v};
    }
