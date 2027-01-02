#include "com_object_internal.hpp"

namespace krnln::com {

namespace {

struct ScopedTypeBinding {
    ComPtr<ITypeInfo> owner;
    DESCKIND          kind = DESCKIND_NONE;
    BINDPTR           bp{};

    ScopedTypeBinding() noexcept = default;
    ~ScopedTypeBinding() noexcept { reset(); }

    ScopedTypeBinding(const ScopedTypeBinding&) = delete;
    ScopedTypeBinding& operator=(const ScopedTypeBinding&) = delete;

    void reset() noexcept {
        if (owner) {
            if (kind == DESCKIND_FUNCDESC && bp.lpfuncdesc) {
                owner->ReleaseFuncDesc(bp.lpfuncdesc);
            } else if ((kind == DESCKIND_VARDESC || kind == DESCKIND_IMPLICITAPPOBJ) && bp.lpvardesc) {
                owner->ReleaseVarDesc(bp.lpvardesc);
            } else if (kind == DESCKIND_TYPECOMP && bp.lptcomp) {
                bp.lptcomp->Release();
            }
        }
        kind = DESCKIND_NONE;
        memset(&bp, 0, sizeof(bp));
        owner.reset();
    }
};

struct ScopedArgVariants {
    SmallBuf<VARIANT, 8> values;
    SmallBuf<VARIANT, 8> refs;

    bool init(size_t count) noexcept {
        if (!values.resize_zero(count) || !refs.resize_zero(count)) {
            return false;
        }
        for (size_t i = 0; i < count; ++i) {
            VariantInit(&values[i]);
            VariantInit(&refs[i]);
        }
        return true;
    }

    void clear() noexcept {
        for (size_t i = 0; i < values.size(); ++i) {
            if ((values[i].vt & VT_BYREF) == 0) {
                (void)VariantClear(&values[i]);
            }
            (void)VariantClear(&refs[i]);
        }
        values.reset();
        refs.reset();
    }

    ~ScopedArgVariants() noexcept { clear(); }
};

struct ScopedExcepInfo {
    EXCEPINFO info{};

    ScopedExcepInfo() noexcept = default;
    ~ScopedExcepInfo() noexcept { reset(); }

    ScopedExcepInfo(const ScopedExcepInfo&) = delete;
    ScopedExcepInfo& operator=(const ScopedExcepInfo&) = delete;

    void reset() noexcept {
        if (info.bstrSource) {
            SysFreeString(info.bstrSource);
        }
        if (info.bstrDescription) {
            SysFreeString(info.bstrDescription);
        }
        if (info.bstrHelpFile) {
            SysFreeString(info.bstrHelpFile);
        }
        memset(&info, 0, sizeof(info));
    }
};

} // namespace

} // namespace krnln::com

using namespace krnln::com;

extern "C" {

void EASY_COM_CDECL easy_com_cmd_invoke(
    EasyMDataInf* ret,
    int32_t argc,
    const EasyMDataInf* args,
    uint32_t ret_dt,
    int32_t mode) {
    try {
        ensure_com_init_impl();
        if (!args || argc < 2) {
            finish_com_invoke(ret, ret_dt, -5);
            return;
        }

        const EasyMDataInf s0 = read_slot(args + 0);
        const auto* obj = static_cast<const EasyComObjectStorage*>(s0.value.compound_data);
        auto* source = obj ? static_cast<IUnknown*>(obj->unk) : nullptr;
        if (!source) {
            finish_com_invoke(ret, ret_dt, -1);
            return;
        }

        ComPtr<IDispatch> dispatch;
        if (FAILED(source->QueryInterface(IID_IDispatch, dispatch.put_void())) || !dispatch) {
            finish_com_invoke(ret, ret_dt, -2);
            return;
        }

        const EasyMDataInf s1 = read_slot(args + 1);
        WideBuf wname;
        if (s1.dt_data_type == EASY_SDT_TEXT) {
            (void)host_cstr_to_wide(s1.value.text_ptr, wname);
        }
        if (wname.empty()) {
            finish_com_invoke(ret, ret_dt, -3);
            return;
        }

        const LCID locale = GetUserDefaultLCID();

        DISPID dispid = DISPID_UNKNOWN;
        WORD invoke_flags = 0;
        int32_t expected = 0;
        bool accepts_extra = true;
        bool has_type_binding = false;
        ELEMDESC* params = nullptr;
        ScopedTypeBinding binding;

        // 1. Prefer ITypeInfo / ITypeComp binding for accurate ByRef & parameter types.
        ComPtr<ITypeInfo> ti;
        ComPtr<ITypeComp> tc;
        if (SUCCEEDED(dispatch->GetTypeInfo(0, locale, ti.put())) && ti &&
            SUCCEEDED(ti->GetTypeComp(tc.put())) && tc) {
            static constexpr WORD kGetModes[]  = { INVOKE_PROPERTYGET, INVOKE_FUNC };
            static constexpr WORD kSetModes[]  = { INVOKE_PROPERTYPUT, INVOKE_PROPERTYPUTREF };
            static constexpr WORD kCallModes[] = {
                INVOKE_FUNC, INVOKE_PROPERTYGET, INVOKE_PROPERTYPUT, INVOKE_PROPERTYPUTREF
            };

            const WORD* modes = kCallModes;
            size_t mode_count = sizeof(kCallModes) / sizeof(kCallModes[0]);
            if (mode == EASY_COM_MODE_GET_PROPERTY) {
                modes = kGetModes;
                mode_count = sizeof(kGetModes) / sizeof(kGetModes[0]);
            } else if (mode == EASY_COM_MODE_SET_PROPERTY) {
                modes = kSetModes;
                mode_count = sizeof(kSetModes) / sizeof(kSetModes[0]);
            }

            const ULONG hash = LHashValOfNameSys(SYS_WIN32, locale, wname.c_str());

            for (size_t mi = 0; mi < mode_count; ++mi) {
                binding.reset();
                if (SUCCEEDED(tc->Bind(
                        wname.data(),
                        hash,
                        modes[mi],
                        binding.owner.put(),
                        &binding.kind,
                        &binding.bp))) {
                    if (binding.kind == DESCKIND_FUNCDESC && binding.bp.lpfuncdesc) {
                        const FUNCDESC* fn_desc = binding.bp.lpfuncdesc;
                        dispid = fn_desc->memid;
                        invoke_flags = static_cast<WORD>(fn_desc->invkind);
                        expected = fn_desc->cParams;
                        accepts_extra = (fn_desc->cParamsOpt == -1);
                        params = fn_desc->lprgelemdescParam;
                        has_type_binding = true;
                        break;
                    }
                    if ((binding.kind == DESCKIND_VARDESC || binding.kind == DESCKIND_IMPLICITAPPOBJ) &&
                        binding.bp.lpvardesc) {
                        VARDESC* vd = binding.bp.lpvardesc;
                        dispid = vd->memid;
                        invoke_flags = INVOKE_PROPERTYGET;
                        expected = 0;
                        accepts_extra = false;
                        if (mode == EASY_COM_MODE_SET_PROPERTY) {
                            expected = 1;
                            params = &vd->elemdescVar;
                            const VARTYPE vt = static_cast<VARTYPE>(
                                get_vartype_from_typedesc(binding.owner.get(), &params->tdesc) & ~VT_BYREF);
                            invoke_flags = ((vt & VT_ARRAY) != 0 || vt == VT_UNKNOWN || vt == VT_DISPATCH)
                                               ? static_cast<WORD>(INVOKE_PROPERTYPUTREF)
                                               : static_cast<WORD>(INVOKE_PROPERTYPUT);
                        }
                        has_type_binding = true;
                        break;
                    }
                    binding.reset();
                }
            }
        }

        // 2. Fallback to IDispatch::GetIDsOfNames.
        if (!has_type_binding) {
            LPOLESTR name_ptr = wname.data();
            if (FAILED(dispatch->GetIDsOfNames(IID_NULL, &name_ptr, 1, locale, &dispid))) {
                finish_com_invoke(ret, ret_dt, -3);
                return;
            }
            if (mode == EASY_COM_MODE_GET_PROPERTY) {
                invoke_flags = DISPATCH_PROPERTYGET;
            } else if (mode == EASY_COM_MODE_SET_PROPERTY) {
                invoke_flags = DISPATCH_PROPERTYPUT;
            } else {
                invoke_flags = DISPATCH_METHOD | DISPATCH_PROPERTYGET;
            }
        }

        // Trim trailing omitted arguments.
        int32_t count = argc - 2;
        while (count > 0) {
            const EasyMDataInf tail = read_slot(args + (count + 1));
            if (tail.dt_data_type == EASY_SDT_NULL) {
                --count;
            } else {
                break;
            }
        }

        if (has_type_binding && count > expected && (!accepts_extra || expected == 0)) {
            finish_com_invoke(ret, ret_dt, -5);
            return;
        }

        const size_t ucount = static_cast<size_t>(count);
        ScopedArgVariants arg_vars;
        if (!arg_vars.init(ucount)) {
            finish_com_invoke(ret, ret_dt, -18);
            return;
        }

        for (size_t i = 0; i < ucount; ++i) {
            const int32_t orig = count - static_cast<int32_t>(i) - 1;
            const EasyMDataInf* a = args + (orig + 2);
            const EasyMDataInf slot = read_slot(a);
            if ((slot.dt_data_type & ~EASY_DT_IS_VAR) == EASY_SDT_NULL) {
                arg_vars.values[i].vt = VT_ERROR;
                arg_vars.values[i].scode = DISP_E_PARAMNOTFOUND;
                continue;
            }

            VARTYPE requested = VT_VARIANT;
            USHORT param_flags = 0;
            if (has_type_binding && params && expected > 0) {
                const int32_t pidx = orig < expected ? orig : (expected - 1);
                requested = get_vartype_from_typedesc(binding.owner.get(), &params[pidx].tdesc);
                param_flags = params[pidx].paramdesc.wParamFlags;
            }

            const bool by_ref = (requested & VT_BYREF) != 0;
            VARIANT& backing = by_ref ? arg_vars.refs[i] : arg_vars.values[i];
            if (!marshal_com_argument_impl(a, static_cast<VARTYPE>(requested & VT_TYPEMASK), backing)) {
                finish_com_invoke(ret, ret_dt, -7);
                return;
            }

            const bool is_out_var =
                by_ref &&
                ((param_flags & PARAMFLAG_FOUT) != 0) &&
                ((slot.dt_data_type & EASY_DT_IS_VAR) != 0);

            if (backing.vt == VT_EMPTY && !is_out_var) {
                arg_vars.values[i].vt = VT_ERROR;
                arg_vars.values[i].scode = DISP_E_PARAMNOTFOUND;
            } else if (by_ref) {
                if ((requested & VT_ARRAY) != 0) {
                    if ((arg_vars.refs[i].vt & (VT_ARRAY | VT_BYREF)) == VT_ARRAY) {
                        arg_vars.values[i].vt = static_cast<VARTYPE>(
                            (arg_vars.refs[i].vt & VT_TYPEMASK) | VT_BYREF | VT_ARRAY);
                        arg_vars.values[i].pparray = &arg_vars.refs[i].parray;
                        continue;
                    }
                } else if (arg_vars.refs[i].vt != VT_ERROR) {
                    const VARTYPE base = static_cast<VARTYPE>(requested & VT_TYPEMASK);
                    if (base == VT_VARIANT) {
                        arg_vars.values[i].vt = VT_VARIANT | VT_BYREF;
                        arg_vars.values[i].pvarVal = &arg_vars.refs[i];
                        continue;
                    }
                    if (base != VT_RECORD) {
                        bool converted = (arg_vars.refs[i].vt == base);
                        if (!converted) {
                            if (base == VT_UNKNOWN && arg_vars.refs[i].vt == VT_DISPATCH) {
                                ComPtr<IUnknown> unk;
                                if (arg_vars.refs[i].pdispVal) {
                                    (void)arg_vars.refs[i].pdispVal->QueryInterface(IID_IUnknown, unk.put_void());
                                }
                                (void)VariantClear(&arg_vars.refs[i]);
                                arg_vars.refs[i].vt = VT_UNKNOWN;
                                arg_vars.refs[i].punkVal = unk.detach();
                                converted = true;
                            } else if (base == VT_DISPATCH && arg_vars.refs[i].vt == VT_UNKNOWN) {
                                ComPtr<IDispatch> d;
                                if (arg_vars.refs[i].punkVal) {
                                    (void)arg_vars.refs[i].punkVal->QueryInterface(IID_IDispatch, d.put_void());
                                }
                                (void)VariantClear(&arg_vars.refs[i]);
                                arg_vars.refs[i].vt = VT_DISPATCH;
                                arg_vars.refs[i].pdispVal = d.detach();
                                converted = true;
                            } else {
                                converted = SUCCEEDED(VariantChangeType(&arg_vars.refs[i], &arg_vars.refs[i], 0, base));
                            }
                        }
                        if (converted && make_ref_variant(arg_vars.values[i], arg_vars.refs[i])) {
                            continue;
                        }
                    }
                }
                arg_vars.values[i] = arg_vars.refs[i];
                memset(&arg_vars.refs[i], 0, sizeof(VARIANT));
                VariantInit(&arg_vars.refs[i]);
            }
        }

        DISPID put_id = DISPID_PROPERTYPUT;
        const bool is_put = (invoke_flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) != 0;
        if (is_put && ucount == 0) {
            finish_com_invoke(ret, ret_dt, -14);
            return;
        }
        const bool has_put_named = is_put && ucount > 0;
        DISPPARAMS dp{};
        dp.rgvarg            = ucount > 0 ? arg_vars.values.data() : nullptr;
        dp.rgdispidNamedArgs = has_put_named ? &put_id : nullptr;
        dp.cArgs             = static_cast<UINT>(ucount);
        dp.cNamedArgs        = has_put_named ? 1u : 0u;

        ScopedVariant returned;
        ScopedExcepInfo excep;
        UINT arg_err = UINT_MAX;

        HRESULT hr = dispatch->Invoke(
            dispid,
            IID_NULL,
            locale,
            invoke_flags,
            &dp,
            mode == EASY_COM_MODE_SET_PROPERTY ? nullptr : &returned.v,
            &excep.info,
            &arg_err);

        // Retry with DISPATCH_PROPERTYPUTREF when typelib-less PROPERTYPUT fails on an object value.
        if (FAILED(hr) &&
            !has_type_binding &&
            mode == EASY_COM_MODE_SET_PROPERTY &&
            invoke_flags == DISPATCH_PROPERTYPUT &&
            ucount > 0 &&
            (arg_vars.values[0].vt == VT_DISPATCH || arg_vars.values[0].vt == VT_UNKNOWN)) {
            excep.reset();
            hr = dispatch->Invoke(
                dispid,
                IID_NULL,
                locale,
                DISPATCH_PROPERTYPUTREF,
                &dp,
                nullptr,
                &excep.info,
                &arg_err);
        }

        WideBuf excep_msg;
        if (hr == DISP_E_EXCEPTION) {
            if (excep.info.pfnDeferredFillIn) {
                (void)excep.info.pfnDeferredFillIn(&excep.info);
            }
            if (excep.info.bstrDescription) {
                (void)excep_msg.assign(excep.info.bstrDescription, SysStringLen(excep.info.bstrDescription));
            } else if (excep.info.bstrSource) {
                (void)excep_msg.assign(excep.info.bstrSource, SysStringLen(excep.info.bstrSource));
            }
        }
        excep.reset();

        if (FAILED(hr)) {
            finish_com_invoke(ret, ret_dt, hresult_to_com_err(hr), excep_msg.empty() ? nullptr : excep_msg.c_str());
            return;
        }

        // Write back ByRef PARAMFLAG_FOUT parameters.
        if (has_type_binding && params && expected > 0) {
            for (size_t i = 0; i < ucount; ++i) {
                const int32_t orig = count - static_cast<int32_t>(i) - 1;
                const int32_t pidx = orig < expected ? orig : (expected - 1);
                const EasyMDataInf* a_ptr = args + (orig + 2);
                const EasyMDataInf a_slot = read_slot(a_ptr);
                if ((arg_vars.values[i].vt & VT_BYREF) != 0 &&
                    (a_slot.dt_data_type & EASY_DT_IS_VAR) != 0 &&
                    (params[pidx].paramdesc.wParamFlags & PARAMFLAG_FOUT) != 0) {
                    (void)fill_data_inf(
                        arg_vars.values[i],
                        a_slot.dt_data_type & ~EASY_DT_IS_VAR,
                        const_cast<EasyMDataInf*>(a_ptr),
                        true);
                }
            }
        }

        arg_vars.clear();
        binding.reset();

        if (mode == EASY_COM_MODE_SET_PROPERTY) {
            write_bool(ret, true);
            set_com_err(0);
            return;
        }

        if (ret_dt != EASY_SDT_NULL) {
            if (!fill_data_inf(returned.v, ret_dt, ret, false)) {
                finish_com_invoke(ret, ret_dt, -8);
                return;
            }
        } else {
            write_null(ret);
        }
        set_com_err(0);
    } catch (...) {
        finish_com_invoke(ret, ret_dt, -18);
    }
}

} // extern "C"
