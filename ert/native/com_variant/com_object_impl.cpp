#include "com_object_internal.hpp"

namespace krnln::com {

namespace {

// Thread-local COM error state (trivial POD: no TLS destructor hazard).
struct ComErrState {
    int32_t code;
    wchar_t detail[1024];
};

thread_local ComErrState g_com_err = {};

bool parse_clsid_or_progid(const WideBuf& text, CLSID& out_clsid) noexcept {
    out_clsid = GUID_NULL;
    if (text.empty()) {
        return false;
    }
    const wchar_t* w = text.c_str();
    if (w[0] == L'{' && SUCCEEDED(CLSIDFromString(w, &out_clsid))) {
        return true;
    }
    if (SUCCEEDED(CLSIDFromProgID(w, &out_clsid))) {
        return true;
    }
    if (SUCCEEDED(CLSIDFromString(w, &out_clsid))) {
        return true;
    }
    return false;
}

bool resolve_iid_from_name(const wchar_t* name, IID& out_iid) noexcept {
    out_iid = GUID_NULL;
    if (!name || *name == L'\0') {
        out_iid = IID_IDispatch;
        return true;
    }
    if (name[0] == L'{') {
        return SUCCEEDED(IIDFromString(name, &out_iid));
    }
    if (_wcsicmp(name, L"IUnknown") == 0)     { out_iid = IID_IUnknown; return true; }
    if (_wcsicmp(name, L"IDispatch") == 0)    { out_iid = IID_IDispatch; return true; }
    if (_wcsicmp(name, L"IPicture") == 0)     { out_iid = IID_IPicture; return true; }
    if (_wcsicmp(name, L"IPictureDisp") == 0) { out_iid = IID_IPictureDisp; return true; }
    if (_wcsicmp(name, L"IFont") == 0)        { out_iid = IID_IFont; return true; }
    if (_wcsicmp(name, L"IFontDisp") == 0)    { out_iid = IID_IFontDisp; return true; }

    HKEY h_root = nullptr;
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, L"Interface", 0, KEY_READ, &h_root) == ERROR_SUCCESS && h_root) {
        wchar_t subkey[128]{};
        wchar_t val[256]{};
        for (DWORD idx = 0;; ++idx) {
            DWORD sublen = static_cast<DWORD>(sizeof(subkey) / sizeof(subkey[0]));
            if (RegEnumKeyExW(h_root, idx, subkey, &sublen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
                break;
            }
            DWORD val_bytes = sizeof(val);
            DWORD reg_ty = 0;
            if (RegGetValueW(h_root, subkey, nullptr, RRF_RT_REG_SZ, &reg_ty, val, &val_bytes) == ERROR_SUCCESS) {
                val[(sizeof(val) / sizeof(val[0])) - 1] = L'\0';
                if (_wcsicmp(val, name) == 0) {
                    const bool ok = SUCCEEDED(IIDFromString(subkey, &out_iid));
                    RegCloseKey(h_root);
                    return ok;
                }
            }
        }
        RegCloseKey(h_root);
    }

    return SUCCEEDED(IIDFromString(name, &out_iid));
}

} // namespace

void set_com_err(int32_t code, const wchar_t* detail) noexcept {
    g_com_err.code = code;
    if (detail && *detail != L'\0') {
        size_t i = 0;
        constexpr size_t kMaxChars = (sizeof(g_com_err.detail) / sizeof(g_com_err.detail[0])) - 1u;
        for (; i < kMaxChars && detail[i] != L'\0'; ++i) {
            g_com_err.detail[i] = detail[i];
        }
        g_com_err.detail[i] = L'\0';
    } else {
        g_com_err.detail[0] = L'\0';
    }
}

const wchar_t* get_com_err_wide() noexcept {
    if (g_com_err.detail[0] != L'\0') {
        return g_com_err.detail;
    }
    switch (g_com_err.code) {
    case 0:   return L"";
    case -1:  return L"对象内容为空";
    case -2:  return L"所指定对象不支持自动化接口 (IDispatch)";
    case -3:  return L"未找到所指定的属性或方法";
    case -4:  return L"无法获取所指定对象的类型信息";
    case -5:  return L"所提供的参数数目过多";
    case -6:  return L"所指定对象不是有效的字体或图片对象";
    case -7:  return L"所提供的参数类型不匹配";
    case -8:  return L"无法将返回值转换为指定的数据类型";
    case -9:  return L"被调用方法或属性抛出异常";
    case -10: return L"对象成员不存在";
    case -11: return L"无效的命名参数";
    case -12: return L"参数类型错误";
    case -13: return L"参数数值溢出";
    case -14: return L"所提供的参数数目错误";
    case -15: return L"缺少必需的参数";
    case -16: return L"未知的接口或成员名称";
    case -17: return L"不支持此调用方式";
    default:  return L"未知的 COM 调用错误";
    }
}

int32_t hresult_to_com_err(HRESULT hr) noexcept {
    switch (hr) {
    case DISP_E_EXCEPTION:        return -9;
    case DISP_E_MEMBERNOTFOUND:   return -10;
    case DISP_E_PARAMNOTFOUND:    return -11;
    case DISP_E_TYPEMISMATCH:
    case DISP_E_BADVARTYPE:       return -12;
    case DISP_E_OVERFLOW:         return -13;
    case DISP_E_BADPARAMCOUNT:    return -14;
    case DISP_E_PARAMNOTOPTIONAL: return -15;
    case DISP_E_UNKNOWNNAME:
    case DISP_E_UNKNOWNINTERFACE: return -16;
    case DISP_E_NONAMEDARGS:
    case DISP_E_NOTACOLLECTION:   return -17;
    default:                      return -18;
    }
}

bool is_com_lib_packed_object(uint32_t dt) noexcept {
    if (is_com_object_type(dt)) {
        return false;
    }
    const uintptr_t ret = host_notify(EASY_NAS_GET_LIB_DATA_TYPE_INFO, static_cast<uintptr_t>(dt), 0);
    if (ret == 0 || ret == ~static_cast<uintptr_t>(0)) {
        return false;
    }
    const auto* info = reinterpret_cast<const LibDataTypeInfoPrefix*>(ret);
    return (info->state & 0x01000000u) != 0u;
}

} // namespace krnln::com

using namespace krnln::com;

extern "C" {

void EASY_COM_CDECL easy_com_obj_init(EasyComObjectStorage* storage) {
    try {
        if (!storage) {
            return;
        }
        storage->unk = nullptr;
        storage->data = nullptr;
    } catch (...) {
    }
}

void EASY_COM_CDECL easy_com_obj_clear(EasyComObjectStorage* storage) {
    try {
        free_com_obj_storage(storage);
    } catch (...) {
    }
}

void EASY_COM_CDECL easy_com_obj_copy(EasyComObjectStorage* dst, const EasyComObjectStorage* src) {
    try {
        if (!dst || dst == src) {
            return;
        }
        dst->unk = nullptr;
        dst->data = nullptr;
        if (src && src->unk) {
            dst->unk = src->unk;
            static_cast<IUnknown*>(dst->unk)->AddRef();
        }
    } catch (...) {
    }
}

EasyComObjectStorage* EASY_COM_CDECL easy_com_obj_alloc(void* unk, int32_t add_ref) {
    try {
        return alloc_com_obj_storage(static_cast<IUnknown*>(unk), add_ref != 0);
    } catch (...) {
        return nullptr;
    }
}

void EASY_COM_CDECL easy_com_cmd_copy(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_null(ret);
        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        easy_com_obj_copy(
            static_cast<EasyComObjectStorage*>(s0.value.compound_data),
            static_cast<const EasyComObjectStorage*>(s1.value.compound_data));
    } catch (...) {
        write_null(ret);
    }
}

void EASY_COM_CDECL easy_com_cmd_clear(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_null(ret);
        EasyMDataInf s0{};
        if (arg_at(args, argc, 0, s0)) {
            free_com_obj_storage(static_cast<EasyComObjectStorage*>(s0.value.compound_data));
        }
    } catch (...) {
        write_null(ret);
    }
}

void EASY_COM_CDECL easy_com_cmd_create_object(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst = static_cast<EasyComObjectStorage*>(s0.value.compound_data);
        if (!dst) {
            return;
        }
        free_com_obj_storage(dst);

        WideBuf target;
        if (s1.dt_data_type == EASY_SDT_TEXT) {
            (void)host_cstr_to_wide(s1.value.text_ptr, target);
        }
        CLSID clsid{};
        if (!parse_clsid_or_progid(target, clsid)) {
            return;
        }

        // Optional type library file (arg 2).
        EasyMDataInf s2{};
        if (arg_at(args, argc, 2, s2) && s2.dt_data_type == EASY_SDT_TEXT && s2.value.text_ptr && *s2.value.text_ptr) {
            WideBuf wtlb;
            if (host_cstr_to_wide(s2.value.text_ptr, wtlb) && !wtlb.empty()) {
                ComPtr<ITypeLib> tlib;
                if (SUCCEEDED(LoadTypeLibEx(wtlb.c_str(), REGKIND_NONE, tlib.put())) && tlib) {
                    ComPtr<ITypeInfo> ti;
                    (void)tlib->GetTypeInfoOfGuid(clsid, ti.put());
                }
            }
        }

        ComPtr<IUnknown> unk;
        const HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_ALL, IID_IUnknown, unk.put_void());
        if (FAILED(hr) || !unk) {
            return;
        }
        dst->unk = unk.detach();
        dst->data = nullptr;
        write_bool(ret, true);
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_com_cmd_get_object(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst = static_cast<EasyComObjectStorage*>(s0.value.compound_data);
        if (!dst) {
            return;
        }
        free_com_obj_storage(dst);

        WideBuf target;
        if (s1.dt_data_type == EASY_SDT_TEXT) {
            (void)host_cstr_to_wide(s1.value.text_ptr, target);
        }
        if (target.empty()) {
            return;
        }

        ComPtr<IUnknown> unk;
        CLSID clsid{};
        if (parse_clsid_or_progid(target, clsid)) {
            if (SUCCEEDED(GetActiveObject(clsid, nullptr, unk.put())) && unk) {
                dst->unk = unk.detach();
                dst->data = nullptr;
                write_bool(ret, true);
                return;
            }
        }

        if (SUCCEEDED(CoGetObject(target.c_str(), nullptr, IID_IUnknown, unk.put_void())) && unk) {
            dst->unk = unk.detach();
            dst->data = nullptr;
            write_bool(ret, true);
        }
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_com_cmd_is_empty(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        bool empty = true;
        EasyMDataInf s0{};
        if (arg_at(args, argc, 0, s0) && s0.value.compound_data) {
            const auto* obj = static_cast<const EasyComObjectStorage*>(s0.value.compound_data);
            if (obj->unk) {
                empty = false;
            }
        }
        write_bool(ret, empty);
    } catch (...) {
        write_bool(ret, true);
    }
}

void EASY_COM_CDECL easy_com_cmd_is_equal(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        const auto* a = static_cast<const EasyComObjectStorage*>(s0.value.compound_data);
        const auto* b = static_cast<const EasyComObjectStorage*>(s1.value.compound_data);
        auto* ua = a ? static_cast<IUnknown*>(a->unk) : nullptr;
        auto* ub = b ? static_cast<IUnknown*>(b->unk) : nullptr;
        if (ua == ub) {
            write_bool(ret, true);
            return;
        }
        if (!ua || !ub) {
            return;
        }
        ComPtr<IUnknown> ca;
        ComPtr<IUnknown> cb;
        if (SUCCEEDED(ua->QueryInterface(IID_IUnknown, ca.put_void())) &&
            SUCCEEDED(ub->QueryInterface(IID_IUnknown, cb.put_void()))) {
            write_bool(ret, ca.get() == cb.get());
        }
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_com_cmd_get_error_text(EasyMDataInf* ret, int32_t /*argc*/, const EasyMDataInf* /*args*/) {
    try {
        const wchar_t* w = get_com_err_wide();
        write_host_text_wide(ret, w, wcslen(w));
    } catch (...) {
        write_host_empty_text(ret);
    }
}

void EASY_COM_CDECL easy_com_cmd_view_obj_inf(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_null(ret);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        if (!arg_at(args, argc, 0, s0) || !s0.value.compound_data) {
            return;
        }
        const auto* obj = static_cast<const EasyComObjectStorage*>(s0.value.compound_data);
        if (!obj->unk) {
            return;
        }

        ComPtr<IDispatch> disp;
        if (FAILED(static_cast<IUnknown*>(obj->unk)->QueryInterface(IID_IDispatch, disp.put_void())) || !disp) {
            return;
        }

        ComPtr<ITypeInfo> ti;
        if (FAILED(disp->GetTypeInfo(0, GetUserDefaultLCID(), ti.put())) || !ti) {
            return;
        }

        TYPEATTR* attr = nullptr;
        if (FAILED(ti->GetTypeAttr(&attr)) || !attr) {
            return;
        }

        ScopedBstr type_name;
        (void)ti->GetDocumentation(MEMBERID_NIL, type_name.put(), nullptr, nullptr, nullptr);

        WideBuf summary;
        (void)summary.assign_cstr(L"COM Interface: ");
        if (type_name.bstr && SysStringLen(type_name.bstr) > 0) {
            (void)summary.append(type_name.bstr, SysStringLen(type_name.bstr));
        } else {
            (void)summary.append_cstr(L"(unnamed)");
        }
        (void)summary.append_cstr(L"\r\n\r\nMembers:\r\n");

        const UINT max_show = attr->cFuncs < 40u ? attr->cFuncs : 40u;
        for (UINT i = 0; i < max_show; ++i) {
            FUNCDESC* fd = nullptr;
            if (SUCCEEDED(ti->GetFuncDesc(i, &fd)) && fd) {
                ScopedBstr mname;
                if (SUCCEEDED(ti->GetDocumentation(fd->memid, mname.put(), nullptr, nullptr, nullptr)) && mname.bstr) {
                    (void)summary.append_cstr(L"  - ");
                    (void)summary.append(mname.bstr, SysStringLen(mname.bstr));
                    (void)summary.append_cstr(L"\r\n");
                }
                ti->ReleaseFuncDesc(fd);
            }
        }
        if (attr->cFuncs > max_show) {
            (void)summary.append_cstr(L"  ...\r\n");
        }
        ti->ReleaseTypeAttr(attr);

        MessageBoxW(GetActiveWindow(), summary.c_str(), L"COM Object Info", MB_OK | MB_ICONINFORMATION);
    } catch (...) {
        write_null(ret);
    }
}

void EASY_COM_CDECL easy_com_cmd_query_interface(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst = static_cast<EasyComObjectStorage*>(s0.value.compound_data);
        if (!dst) {
            return;
        }

        WideBuf if_name;
        bool has_if_name = false;
        EasyMDataInf s2{};
        if (arg_at(args, argc, 2, s2) && s2.dt_data_type == EASY_SDT_TEXT) {
            (void)host_cstr_to_wide(s2.value.text_ptr, if_name);
            has_if_name = true;
        }

        const uint32_t src_dt = s1.dt_data_type;
        IUnknown* src_unk = nullptr;
        if (is_com_object_type(src_dt) || is_com_lib_packed_object(src_dt)) {
            const auto* src_obj = static_cast<const EasyComObjectStorage*>(s1.value.compound_data);
            src_unk = src_obj ? static_cast<IUnknown*>(src_obj->unk) : nullptr;
        } else if (is_library_data_type(src_dt)) {
            const EasyUnitRef unit = s1.value.unit;
            const uintptr_t h = host_notify(
                EASY_NRS_GET_UNIT_PTR,
                static_cast<uintptr_t>(unit.form_id),
                static_cast<uintptr_t>(unit.unit_id));
            if (h != 0 && h != ~static_cast<uintptr_t>(0)) {
                IID iid{};
                if (resolve_iid_from_name(has_if_name ? if_name.c_str() : nullptr, iid)) {
                    (void)host_notify(
                        EASY_NRS_GET_COM_INTERFACE_IID,
                        static_cast<uintptr_t>(src_dt),
                        reinterpret_cast<uintptr_t>(&iid));
                }
            }
            return;
        }

        if (!src_unk) {
            return;
        }

        IID target_iid{};
        if (!resolve_iid_from_name(has_if_name ? if_name.c_str() : nullptr, target_iid)) {
            return;
        }

        ComPtr<IUnknown> queried;
        if (FAILED(src_unk->QueryInterface(target_iid, queried.put_void())) || !queried) {
            return;
        }
        free_com_obj_storage(dst);
        dst->unk = queried.detach();
        dst->data = nullptr;
        write_bool(ret, true);
    } catch (...) {
        write_bool(ret, false);
    }
}

} // extern "C"
