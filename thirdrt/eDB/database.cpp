#include "components.hpp"
#include "arguments.hpp"

#include <ole2.h>
#include <oleauto.h>
#include <adoint.h>
#include <filesystem>
#include <cfloat>
#include <cwctype>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <vector>

namespace support_components {
namespace {
namespace native = EdbNative;
using Microsoft::WRL::ComPtr;
using Arg = native::Arguments;
using Result = abi::mdata_inf;

constexpr HRESULT kAdoErrProviderNotFound = static_cast<HRESULT>(0x800A0E7AL);
constexpr HRESULT kAdoErrFeatureNotAvailable = static_cast<HRESULT>(0x800A0CB3L);

bool is_provider_not_found(HRESULT hr) {
    return hr == kAdoErrProviderNotFound || hr == REGDB_E_CLASSNOTREG;
}

std::wstring to_lower_copy(std::wstring_view text) {
    std::wstring out(text);
    std::ranges::transform(out, out.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return out;
}

bool contains_icase(std::wstring_view haystack, std::wstring_view needle) {
    return to_lower_copy(haystack).find(to_lower_copy(needle)) != std::wstring::npos;
}

bool replace_icase(std::wstring_view text, std::wstring_view from, std::wstring_view to, std::wstring& out) {
    const auto lower = to_lower_copy(text);
    const auto target = to_lower_copy(from);
    const auto pos = lower.find(target);
    if (pos == std::wstring::npos) return false;
    out.assign(text.substr(0, pos));
    out.append(to);
    out.append(text.substr(pos + from.size()));
    return true;
}

std::wstring quote_identifier(std::wstring_view name) {
    if (name.empty() || name.front() == L'[' || name.find_first_of(L"[]().") != std::wstring_view::npos)
        return std::wstring(name);
    std::wstring out;
    out.reserve(name.size() + 2);
    out.push_back(L'[');
    out.append(name);
    out.push_back(L']');
    return out;
}

std::wstring resolve_access_path(std::wstring_view filename) {
    std::error_code ec;
    const std::filesystem::path p(filename);
    if (p.is_relative() && !std::filesystem::exists(p, ec)) {
        std::wstring module_path(MAX_PATH, L'\0');
        DWORD len = 0;
        for (;;) {
            len = GetModuleFileNameW(nullptr, module_path.data(), static_cast<DWORD>(module_path.size()));
            if (len == 0 || len < module_path.size()) break;
            if (module_path.size() >= 32768) break;
            module_path.resize(module_path.size() * 2);
        }
        if (len > 0) {
            module_path.resize(len);
            const auto candidate = std::filesystem::path(module_path).parent_path() / p;
            if (std::filesystem::exists(candidate, ec)) return candidate.wstring();
        }
    }
    return std::wstring(filename);
}

struct Apartment {
    HRESULT status = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() { if (SUCCEEDED(status)) CoUninitialize(); }
    bool usable() const { return SUCCEEDED(status) || status == RPC_E_CHANGED_MODE; }
};

struct Bstr {
    BSTR value{};
    Bstr() = default;
    explicit Bstr(std::wstring_view text) {
        if (text.size() > UINT_MAX) throw std::length_error("ADO text is too long");
        value = SysAllocStringLen(text.data(), static_cast<UINT>(text.size()));
        if (!value) throw std::bad_alloc();
    }
    Bstr(const Bstr&) = delete;
    Bstr& operator=(const Bstr&) = delete;
    ~Bstr() { SysFreeString(value); }
    std::wstring_view view() const { return value ? std::wstring_view(value, SysStringLen(value)) : L""; }
};

struct Var {
    VARIANT value{};
    Var() = default;
    Var(const Var&) = delete;
    Var& operator=(const Var&) = delete;
    ~Var() { VariantClear(&value); }
    void integer(LONG number) {
        value.vt = VT_I4;
        value.lVal = number;
    }
    void missing() {
        value.vt = VT_ERROR;
        value.scode = DISP_E_PARAMNOTFOUND;
    }
    void text(std::wstring_view text) {
        Bstr string(text);
        value.vt = VT_BSTR;
        value.bstrVal = std::exchange(string.value, nullptr);
    }
    void dispatch(IDispatch* object) {
        object->AddRef();
        value.vt = VT_DISPATCH;
        value.pdispVal = object;
    }
    bool bytes(edk::bytes_view data) {
        if (data.size() > ULONG_MAX) return false;
        value.parray = SafeArrayCreateVector(VT_UI1, 0, static_cast<ULONG>(data.size()));
        if (!value.parray) return false;
        value.vt = VT_ARRAY | VT_UI1;
        if (!data.empty()) {
            void* buffer{};
            if (FAILED(SafeArrayAccessData(value.parray, &buffer))) return false;
            std::memcpy(buffer, data.data(), data.size());
            SafeArrayUnaccessData(value.parray);
        }
        return true;
    }
};

template<class T>
HRESULT create_ado(PCWSTR progid, ComPtr<T>& object) {
    CLSID clsid{};
    const auto result = CLSIDFromProgID(progid, &clsid);
    return FAILED(result) ? result :
        CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(object.ReleaseAndGetAddressOf()));
}

std::wstring quote(std::wstring_view text) {
    std::wstring quoted{L'"'};
    for (const auto ch : text) {
        if (ch == L'"') quoted += L'"';
        quoted += ch;
    }
    quoted += L'"';
    return quoted;
}

void replace_text(char** output, std::wstring_view value) {
    if (!output) return;
    auto* next = edk::host::clone_text(edk::os::from_wide(value));
    if (!next) return;
    edk::host::free(*output);
    *output = next;
}

bool is_open(const auto& ado) {
    LONG state{};
    return ado && SUCCEEDED(ado->get_State(&state)) && (state & adStateOpen) != 0;
}

struct DatabaseUnit : native::Unit {
    explicit DatabaseUnit(PCWSTR title) : Unit({}), title(title) {}
    LPCWSTR window_class() const override { return L"STATIC"; }
    DWORD style() override { return WS_CLIPSIBLINGS | SS_CENTER | SS_CENTERIMAGE; }
    void archive(edk::archive_reader*, edk::archive_writer*) override {}
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    void apply(int) override { SetWindowTextW(window, title); }
    virtual void on_connection_closing() {}
    virtual void run(int command, Result& result, const Arg& args) = 0;
    virtual abi::bool_t property(int index, abi::unit_property_value& value) = 0;
    PCWSTR title;
    Apartment apartment;
};

struct Connection final : DatabaseUnit {
    Connection() : DatabaseUnit(L"数据库连接") {}
    ComPtr<_Connection> ado;
    std::string error, provider, version;
    bool access_mode = false;
    std::vector<std::weak_ptr<DatabaseUnit>> children;

    void attach(const std::shared_ptr<DatabaseUnit>& child) {
        if (!child) return;
        std::erase_if(children, [&](const std::weak_ptr<DatabaseUnit>& w) {
            const auto locked = w.lock();
            return !locked || locked.get() == child.get();
        });
        children.push_back(child);
    }
    void prepare_close() {
        std::erase_if(children, [](const std::weak_ptr<DatabaseUnit>& w) {
            const auto locked = w.lock();
            if (!locked) return true;
            locked->on_connection_closing();
            return false;
        });
    }
    bool succeeded(HRESULT status) {
        if (SUCCEEDED(status)) return true;
        ComPtr<IErrorInfo> info;
        Bstr description;
        if (GetErrorInfo(0, &info) == S_OK && info) info->GetDescription(&description.value);
        if (description.value) error = edk::os::from_wide(description.view());
        else {
            char code[32]{};
            sprintf_s(code, "ADO 0x%08lX", static_cast<unsigned long>(status));
            error = code;
        }
        return false;
    }
    bool init() {
        return ado || (apartment.usable() && succeeded(create_ado(L"ADODB.Connection", ado)));
    }
    bool is_access_provider() const {
        if (access_mode) return true;
        Bstr s;
        if (!ado || FAILED(ado->get_Provider(&s.value))) return false;
        const auto p = s.view();
        return contains_icase(p, L"jet.oledb") || contains_icase(p, L"ace.oledb");
    }
    bool is_persist_provider() const {
        Bstr s;
        if (!ado || FAILED(ado->get_Provider(&s.value))) return false;
        return contains_icase(s.view(), L"mspersist");
    }
    HRESULT try_open(std::wstring_view connection) {
        if (!init()) return E_FAIL;
        if (is_open(ado)) {
            prepare_close();
            if (!succeeded(ado->Close())) return E_FAIL;
        }
        Bstr text(connection);
        const HRESULT hr = ado->Open(text.value, nullptr, nullptr, adOptionUnspecified);
        if (succeeded(hr)) {
            error.clear();
            return S_OK;
        }
        return hr;
    }
    bool open(std::wstring_view connection) {
        access_mode = false;
        const HRESULT hr = try_open(connection);
        if (SUCCEEDED(hr)) return true;
#ifdef _WIN64
        if (is_provider_not_found(hr)) {
            const std::string original_error = error;
            std::wstring alt;
            if (replace_icase(connection, L"Microsoft.Jet.OLEDB.4.0", L"Microsoft.ACE.OLEDB.16.0", alt) &&
                SUCCEEDED(try_open(alt))) {
                access_mode = true;
                return true;
            }
            if (replace_icase(connection, L"Microsoft.Jet.OLEDB.4.0", L"Microsoft.ACE.OLEDB.12.0", alt) &&
                SUCCEEDED(try_open(alt))) {
                access_mode = true;
                return true;
            }
            error = original_error;
        }
#endif
        return false;
    }
    bool access(std::wstring_view filename, std::wstring_view password) {
        if (filename.empty()) return false;
        access_mode = false;
        const auto resolved = resolve_access_path(filename);
        const auto path = std::filesystem::path(resolved);
        const auto ext = to_lower_copy(path.extension().wstring());
        std::wstring suffix = L";Data Source=" + quote(resolved);
        if (!password.empty()) suffix += L";Jet OLEDB:Database Password=" + quote(password);
#ifndef _WIN64
        if (ext != L".accdb") {
            const HRESULT hr = try_open(L"Provider=Microsoft.Jet.OLEDB.4.0" + suffix);
            if (SUCCEEDED(hr)) {
                access_mode = true;
                return true;
            }
            const std::string jet_error = error;
            std::error_code ec;
            const bool file_exists = std::filesystem::exists(path, ec);
            if (is_provider_not_found(hr) || (hr == E_FAIL && file_exists)) {
                if (SUCCEEDED(try_open(L"Provider=Microsoft.ACE.OLEDB.16.0" + suffix)) ||
                    SUCCEEDED(try_open(L"Provider=Microsoft.ACE.OLEDB.12.0" + suffix))) {
                    access_mode = true;
                    return true;
                }
            }
            error = jet_error;
            return false;
        }
#endif
        const HRESULT hr16 = try_open(L"Provider=Microsoft.ACE.OLEDB.16.0" + suffix);
        if (SUCCEEDED(hr16)) {
            access_mode = true;
            return true;
        }
        const std::string err16 = error;
        const HRESULT hr12 = try_open(L"Provider=Microsoft.ACE.OLEDB.12.0" + suffix);
        if (SUCCEEDED(hr12)) {
            access_mode = true;
            return true;
        }
#ifdef _WIN64
        if (is_provider_not_found(hr16) && is_provider_not_found(hr12)) {
            std::wstring odbc = L"Provider=MSDASQL;Driver={Microsoft Access Driver (*.mdb, *.accdb)};DBQ=" + resolved + L";";
            if (!password.empty()) odbc += L"PWD=" + std::wstring(password) + L";";
            if (SUCCEEDED(try_open(odbc))) {
                access_mode = true;
                return true;
            }
            error = "未找到 64 位 Access 数据提供程序（Microsoft.ACE.OLEDB.16.0/12.0），请安装 64 位 Microsoft Access Database Engine 或改用 Win32(x86) 编译以使用系统自带 Jet 4.0。";
            return false;
        }
#endif
        if (is_provider_not_found(hr12) && !is_provider_not_found(hr16)) error = err16;
        return false;
    }
    bool sql_server(const Arg& a) {
        return open(L"Provider=SQLOLEDB;Data Source=" + quote(edk::os::to_wide(a.text(1))) +
            L";Initial Catalog=" + quote(edk::os::to_wide(a.text(2))) +
            L";User ID=" + quote(edk::os::to_wide(a.text(3))) +
            L";Password=" + quote(edk::os::to_wide(a.text(4))));
    }
    bool sql(std::wstring_view sql, int timeout = -1) {
        if (!init()) return false;
        Bstr text(sql);
        long previous{};
        if (timeout >= 0 && (!succeeded(ado->get_CommandTimeout(&previous)) ||
                             !succeeded(ado->put_CommandTimeout(timeout)))) return false;
        Var affected;
        ComPtr<_Recordset> result;
        const bool ok = succeeded(ado->Execute(text.value, &affected.value, adCmdText, &result));
        if (timeout >= 0) ado->put_CommandTimeout(previous);
        return ok;
    }
    bool close() {
        if (is_open(ado)) {
            prepare_close();
            if (!succeeded(ado->Close())) return false;
        }
        access_mode = false;
        ado.Reset();
        return true;
    }
    void run(int cmd, Result& r, const Arg& a) override {
        if (!init()) return;
        long value{};
        switch (cmd) {
        case 0: r.m_bool = open(edk::os::to_wide(a.text(1))); break;
        case 1: r.m_bool = access(edk::os::to_wide(a.text(1)), edk::os::to_wide(a.text(2))); break;
        case 2: r.m_bool = sql_server(a); break;
        case 3: r.m_bool = close(); break;
        case 4: r.m_bool = sql(edk::os::to_wide(a.text(1)), a.integer(2, -1)); break;
        case 5: {
            ConnectModeEnum mode = adModeUnknown;
            if (succeeded(ado->get_Mode(&mode))) r.m_int = mode;
            break;
        }
        case 6: r.m_bool = succeeded(ado->put_Mode(static_cast<ConnectModeEnum>(a.integer(1)))); break;
        case 7: r.m_bool = succeeded(ado->put_ConnectionTimeout(a.integer(1))); break;
        case 8: if (succeeded(ado->get_ConnectionTimeout(&value))) r.m_int = value; break;
        case 9: if (succeeded(ado->BeginTrans(&value))) r.m_int = value; break;
        case 10: r.m_bool = succeeded(ado->CommitTrans()); break;
        case 11: r.m_bool = succeeded(ado->RollbackTrans()); break;
        case 53: r.m_bool = open(L"Provider=MSPersist"); break;
        case 54: r.m_bool = succeeded(ado->put_CommandTimeout(a.integer(1))); break;
        case 55: if (succeeded(ado->get_CommandTimeout(&value))) r.m_int = value; break;
        }
    }
    abi::bool_t property(int index, abi::unit_property_value& v) override {
        Bstr s;
        switch (index) {
        case 0: v.m_szText = error.data(); return true;
        case 1: v.m_bool = is_open(ado); return true;
        case 2:
            if (!init() || FAILED(ado->get_Provider(&s.value))) return false;
            provider = edk::os::from_wide(s.view());
            v.m_szText = provider.data();
            return true;
        case 3:
            if (!init() || FAILED(ado->get_Version(&s.value))) return false;
            version = edk::os::from_wide(s.view());
            v.m_szText = version.data();
            return true;
        default: return false;
        }
    }
};

struct Recordset final : DatabaseUnit {
    Recordset() : DatabaseUnit(L"记录集") {}
    ComPtr<_Recordset> ado;
    std::weak_ptr<Connection> connection;
    std::wstring source, table, criteria;
    SearchDirectionEnum direction = adSearchForward;
    Var bookmark;
    bool deleted_current = false;

    bool init() { return ado || (apartment.usable() && SUCCEEDED(create_ado(L"ADODB.Recordset", ado))); }

    EditModeEnum edit_mode() const {
        EditModeEnum mode = adEditNone;
        if (!is_open(ado) || FAILED(ado->get_EditMode(&mode))) return adEditNone;
        return mode;
    }
    void cancel_pending_edit() {
        if (is_open(ado) && edit_mode() != adEditNone) ado->CancelUpdate();
    }
    void clear_filter() {
        if (!ado) return;
        Var none;
        none.integer(adFilterNone);
        ado->put_Filter(none.value);
    }
    void on_connection_closing() override {
        cancel_pending_edit();
        deleted_current = false;
        VariantClear(&bookmark.value);
    }
    bool touch_empty_new_row() {
        const auto all = fields();
        if (!all) return false;
        long count = 0;
        if (FAILED(all->get_Count(&count))) return false;
        VARIANT null_val{};
        null_val.vt = VT_NULL;
        for (long i = 0; i < count; ++i) {
            Var key;
            key.integer(i);
            ComPtr<Field> f;
            if (FAILED(all->get_Item(key.value, &f)) || !f) continue;
            long attrs = 0;
            if (FAILED(f->get_Attributes(&attrs))) continue;
            if ((attrs & (adFldUpdatable | adFldUnknownUpdatable)) && !(attrs & adFldRowID) &&
                (attrs & adFldIsNullable)) {
                if (SUCCEEDED(f->put_Value(null_val))) return true;
            }
        }
        return false;
    }
    bool close() {
        if (is_open(ado)) {
            cancel_pending_edit();
            if (FAILED(ado->Close())) return false;
            clear_filter();
        }
        table.clear();
        criteria.clear();
        deleted_current = false;
        VariantClear(&bookmark.value);
        return true;
    }
    bool open(std::wstring input, int command, int cursor, bool explicit_cursor, std::wstring table_name = {}) {
        if (cursor < adUseNone || cursor > adUseClient) return false;
        const auto db = connection.lock();
        if (!db || !db->init() || !is_open(db->ado) || !init()) return false;
        if (!input.empty()) source = std::move(input);
        if (source.empty() || !close()) return false;
        CursorLocationEnum location = static_cast<CursorLocationEnum>(cursor);
        if (!explicit_cursor) {
            if (command == adCmdFile || db->is_persist_provider())
                location = adUseClient;
            else if (command == adCmdTable || db->is_access_provider())
                location = adUseServer;
            else
                location = adUseClient;
        }
        if (FAILED(ado->put_CursorLocation(location))) return false;
        Var str, ref;
        str.text(source);
        ref.dispatch(db->ado.Get());
        HRESULT hr = ado->Open(str.value, ref.value, adOpenStatic, adLockOptimistic, command);
        if (FAILED(hr) && hr == kAdoErrFeatureNotAvailable) {
            hr = ado->Open(str.value, ref.value, adOpenStatic, adLockReadOnly, command);
        }
        if (FAILED(hr)) return false;
        deleted_current = false;
        table = command == adCmdTable ? source : std::move(table_name);
        return true;
    }
    bool add_new() {
        if (!is_open(ado)) return false;
        Var missing;
        missing.missing();
        HRESULT hr = ado->AddNew(missing.value, missing.value);
        if (FAILED(hr) && edit_mode() == adEditAdd && touch_empty_new_row()) {
            hr = ado->AddNew(missing.value, missing.value);
        }
        if (FAILED(hr)) return false;
        deleted_current = false;
        return true;
    }
    bool update() {
        if (!is_open(ado)) return false;
        const auto mode = edit_mode();
        if (mode == adEditNone) return true;
        Var missing;
        missing.missing();
        if (SUCCEEDED(ado->Update(missing.value, missing.value))) {
            deleted_current = false;
            return true;
        }
        if (mode == adEditAdd && touch_empty_new_row() &&
            SUCCEEDED(ado->Update(missing.value, missing.value))) {
            deleted_current = false;
            return true;
        }
        return false;
    }
    bool run_nav(auto&& fn) {
        if (!is_open(ado)) return false;
        HRESULT hr = fn();
        if (FAILED(hr) && edit_mode() == adEditAdd) {
            ado->CancelUpdate();
            hr = fn();
        }
        if (FAILED(hr)) return false;
        deleted_current = false;
        return true;
    }
    bool remove(int how) {
        if (!is_open(ado)) return false;
        if (how == adAffectCurrent) {
            if (deleted_current) {
                if (FAILED(ado->MoveNext())) return false;
                deleted_current = false;
            }
            if (at_end(true) || at_end(false)) return false;
            if (FAILED(ado->Delete(adAffectCurrent))) return false;
            deleted_current = true;
            VariantClear(&bookmark.value);
            return true;
        }
        if (how != adAffectAll || table.empty()) return false;
        const auto db = connection.lock();
        cancel_pending_edit();
        if (!db || !db->sql(L"delete from " + quote_identifier(table)) ||
            FAILED(ado->Requery(adOptionUnspecified))) return false;
        deleted_current = false;
        VariantClear(&bookmark.value);
        long count = -1;
        return SUCCEEDED(ado->get_RecordCount(&count)) && count == 0;
    }
    bool save(std::wstring_view destination, PersistFormatEnum format) {
        if (destination.empty() || !is_open(ado)) return false;
        const auto path = std::filesystem::absolute(std::filesystem::path(destination));
        wchar_t temporary[MAX_PATH]{};
        if (!GetTempFileNameW(path.parent_path().c_str(), L"edb", 0, temporary)) return false;
        if (!DeleteFileW(temporary)) return false;
        Var name;
        name.text(temporary);
        if (SUCCEEDED(ado->Save(name.value, format)) &&
            MoveFileExW(temporary, path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        DeleteFileW(temporary);
        return false;
    }
    ComPtr<Fields> fields() const {
        ComPtr<Fields> result;
        if (ado) ado->get_Fields(&result);
        return result;
    }
    static bool numeric_selector(abi::data_type_t type) {
        return abi::GetDataTypeKind(type) == abi::DataTypeKind::System && (type & 0xFF) == 1;
    }
    ComPtr<Field> field(const Arg& a) const {
        if (!a.has(1)) return {};
        Var key;
        const auto type = a.data[1].m_dtDataType;
        if (type == abi::sdt_text) key.text(edk::os::to_wide(a.text(1)));
        else if (numeric_selector(type)) {
            const auto n = type == abi::sdt_int ? a.integer(1) :
                static_cast<int>(edk::host::notify(abi::NotifySys::NrsConvertNumToInt, abi::NotifyPtr(&a.data[1])));
            key.integer(n);
        } else return {};
        const auto all = fields();
        ComPtr<Field> result;
        if (all) all->get_Item(key.value, &result);
        return result;
    }
    bool at_end(bool forward) const {
        VARIANT_BOOL value = VARIANT_TRUE;
        const auto hr = forward ? ado->get_EOF(&value) : ado->get_BOF(&value);
        return FAILED(hr) || value != VARIANT_FALSE;
    }
    bool find(std::wstring text, int search) {
        if (!is_open(ado)) return false;
        if (search != adSearchForward && search != adSearchBackward) return false;
        if (!text.empty()) criteria = std::move(text);
        if (criteria.empty()) return false;
        const auto selected = static_cast<SearchDirectionEnum>(search);
        if (deleted_current) {
            const HRESULT step = selected == adSearchBackward ? ado->MovePrevious() : ado->MoveNext();
            if (FAILED(step)) return false;
            deleted_current = false;
        }
        Var current;
        current.missing();
        Bstr pattern(criteria);
        HRESULT hr = ado->Find(pattern.value, 0, selected, current.value);
        if (FAILED(hr) && edit_mode() == adEditAdd) {
            ado->CancelUpdate();
            hr = ado->Find(pattern.value, 0, selected, current.value);
        }
        if (FAILED(hr) || at_end(true) || at_end(false)) {
            VariantClear(&bookmark.value);
            return false;
        }
        direction = selected;
        deleted_current = false;
        VariantClear(&bookmark.value);
        ado->get_Bookmark(&bookmark.value);
        return true;
    }
    bool find_next() {
        if (!is_open(ado) || criteria.empty()) return false;
        Bstr pattern(criteria);
        Var missing;
        missing.missing();
        HRESULT hr = E_FAIL;
        if (deleted_current) {
            const HRESULT step = direction == adSearchBackward ? ado->MovePrevious() : ado->MoveNext();
            deleted_current = false;
            if (FAILED(step) || at_end(true) || at_end(false)) {
                VariantClear(&bookmark.value);
                return false;
            }
            hr = ado->Find(pattern.value, 0, direction, missing.value);
        } else if (bookmark.value.vt != VT_EMPTY) {
            hr = ado->Find(pattern.value, 1, direction, bookmark.value);
            if (FAILED(hr)) {
                VariantClear(&bookmark.value);
                if (!at_end(true) && !at_end(false))
                    hr = ado->Find(pattern.value, 1, direction, missing.value);
            }
        } else {
            hr = ado->Find(pattern.value, 1, direction, missing.value);
        }
        if (FAILED(hr) || at_end(true) || at_end(false)) return false;
        VariantClear(&bookmark.value);
        ado->get_Bookmark(&bookmark.value);
        return true;
    }
    static bool is_integer_field(DataTypeEnum kind) {
        return kind == adTinyInt || kind == adSmallInt || kind == adInteger ||
               kind == adUnsignedTinyInt || kind == adUnsignedSmallInt ||
               kind == adUnsignedInt || kind == adBigInt;
    }
    bool write(int cmd, Field& field, const Arg& a) {
        if (!a.has(2)) return false;
        const auto& arg = a.data[2];
        Var data;
        auto& value = data.value;
        switch (cmd) {
        case 20: data.text(edk::os::to_wide(a.text(2))); break;
        case 21: value.vt = VT_R8; value.dblVal = arg.m_double; break;
        case 22: value.vt = VT_R4; value.fltVal = arg.m_float; break;
        case 23: data.integer(arg.m_int); break;
        case 24: value.vt = VT_BOOL; value.boolVal = arg.m_bool ? VARIANT_TRUE : VARIANT_FALSE; break;
        case 25: {
            value.vt = VT_DATE;
            value.date = arg.m_date;
            const auto mode = a.integer(3);
            if (mode == 1 || mode == 2) {
                SYSTEMTIME time{};
                if (!VariantTimeToSystemTime(value.date, &time)) return false;
                if (mode == 1) time.wHour = time.wMinute = time.wSecond = time.wMilliseconds = 0;
                else { time.wYear = 1899; time.wMonth = 12; time.wDay = 30; }
                if (!SystemTimeToVariantTime(&time, &value.date)) return false;
            }
            break;
        }
        case 49:
            return arg.m_pBin && data.bytes(a.bytes(2)) && SUCCEEDED(field.AppendChunk(value));
        case 51: data.text(std::to_wstring(arg.m_int64)); break;
        default: return false;
        }
        if (cmd == 21 || cmd == 23) {
            DataTypeEnum kind{};
            if (FAILED(field.get_Type(&kind))) return false;
            if (cmd == 21 && kind != adSingle && kind != adDouble && kind != adCurrency &&
                kind != adNumeric && kind != adDecimal) return false;
            if (cmd == 23 && !is_integer_field(kind)) return false;
        }
        return SUCCEEDED(field.put_Value(value));
    }
    bool read_bytes(Field& field, abi::byte_t** result) {
        if (!result) return false;
        long count{}, flags{};
        if (FAILED(field.get_ActualSize(&count)) || count < 0) return false;
        if (!count) return true;
        if (FAILED(field.get_Attributes(&flags)) || !(flags & adFldLong)) return false;
        Var buffer;
        if (FAILED(field.GetChunk(count, &buffer.value)) || buffer.value.vt != (VT_ARRAY | VT_UI1) ||
            !buffer.value.parray || SafeArrayGetDim(buffer.value.parray) != 1 ||
            buffer.value.parray->rgsabound[0].cElements < static_cast<ULONG>(count)) return false;
        void* data{};
        if (FAILED(SafeArrayAccessData(buffer.value.parray, &data))) return false;
        auto* bin = edk::host::clone_bin(edk::bytes_view(static_cast<abi::byte_t*>(data), static_cast<std::size_t>(count)));
        SafeArrayUnaccessData(buffer.value.parray);
        if (!bin) return false;
        *result = bin;
        return true;
    }
    bool read(int cmd, Field& field, const Arg& a) {
        if (!a.has(2) || !a.data[2].m_pCompoundData) return false;
        auto& out = a.data[2];
        if (cmd == 50) return read_bytes(field, out.m_ppBin);
        Var data, converted;
        const auto read = field.get_Value(&data.value);
        if (FAILED(read)) {
            if (cmd == 26) replace_text(out.m_ppText, L"");
            return false;
        }
        const bool empty = data.value.vt == VT_NULL || data.value.vt == VT_EMPTY;
        DataTypeEnum kind{};
        field.get_Type(&kind);
        auto as = [&](VARTYPE type) {
            return empty || SUCCEEDED(VariantChangeType(&converted.value, &data.value, 0, type));
        };
        switch (cmd) {
        case 26:
            if (empty) {
                replace_text(out.m_ppText, L"");
                return true;
            }
            if (as(VT_BSTR)) {
                replace_text(out.m_ppText, {converted.value.bstrVal, SysStringLen(converted.value.bstrVal)});
                return true;
            }
            replace_text(out.m_ppText, L"");
            return false;
        case 27:
            if ((kind == adSingle || kind == adDouble || kind == adCurrency || kind == adNumeric ||
                 kind == adDecimal) && as(VT_R8)) {
                *out.m_pDouble = converted.value.dblVal;
                return true;
            }
            break;
        case 28:
            if (as(VT_R8)) {
                const double value = converted.value.dblVal;
                *out.m_pFloat = static_cast<float>(std::clamp(value, static_cast<double>(-FLT_MAX),
                                                             static_cast<double>(FLT_MAX)));
                return empty || data.value.vt == VT_R4;
            }
            break;
        case 29:
            if (is_integer_field(kind) && as(VT_I4)) {
                *out.m_pInt = converted.value.lVal;
                return true;
            }
            break;
        case 30:
            if (as(VT_BOOL)) {
                *out.m_pBool = converted.value.boolVal != VARIANT_FALSE;
                return true;
            }
            break;
        case 31:
            if (as(VT_DATE)) {
                *out.m_pDate = converted.value.date;
                return true;
            }
            break;
        case 52:
            if (kind == adBigInt && as(VT_I8)) {
                *out.m_pInt64 = converted.value.llVal;
                return true;
            }
            break;
        }
        return false;
    }

    void run(int cmd, Result& r, const Arg& a) override {
        if (!init()) return;
        const auto text = [&] (int arg) { return edk::os::to_wide(a.text(arg)); };
        switch (cmd) {
        case 12: {
            const auto db = a.unit<Connection>(1);
            if (db) {
                connection = db;
                db->attach(a.unit<DatabaseUnit>(0));
                r.m_bool = TRUE;
            }
            return;
        }
        case 13:
            if (const auto db = connection.lock()) r.m_unit = {db->id.form, db->id.unit};
            return;
        case 14: r.m_bool = open(text(1), a.integer(2), a.integer(3, adUseClient), a.has(3)); return;
        case 15: {
            const auto t = text(1);
            r.m_bool = open(L"select * from " + quote_identifier(t) + L" order by " + text(2),
                            adCmdText, adUseClient, false, t);
            return;
        }
        case 16: close(); return;
        case 17: r.m_bool = add_new(); return;
        case 18: r.m_bool = update(); return;
        case 19: r.m_bool = remove(a.integer(1)); return;
        case 32: r.m_bool = save(text(1), adPersistXML); return;
        case 33: r.m_bool = save(text(1), adPersistADTG); return;
        case 34: r.m_bool = run_nav([&] { return ado->MoveFirst(); }); return;
        case 35: r.m_bool = run_nav([&] { return ado->MoveLast(); }); return;
        case 36: r.m_bool = run_nav([&] { return ado->MoveNext(); }); return;
        case 37: r.m_bool = run_nav([&] { return ado->MovePrevious(); }); return;
        case 38: {
            Var start;
            start.integer(adBookmarkFirst);
            r.m_bool = run_nav([&] { return ado->Move(a.integer(1), start.value); });
            return;
        }
        case 45: r.m_bool = find(text(1), a.integer(2)); return;
        case 46: r.m_bool = find_next(); return;
        case 47: {
            Var filter;
            const auto expr = text(1);
            if (expr.empty()) filter.integer(adFilterNone);
            else filter.text(expr);
            HRESULT hr = ado->put_Filter(filter.value);
            if (FAILED(hr) && is_open(ado) && edit_mode() == adEditAdd) {
                ado->CancelUpdate();
                hr = ado->put_Filter(filter.value);
            }
            if (SUCCEEDED(hr)) {
                deleted_current = false;
                VariantClear(&bookmark.value);
                r.m_bool = TRUE;
            }
            return;
        }
        case 48: {
            const auto t = text(1);
            r.m_bool = open(L"select * from " + quote_identifier(t) + L" where " + text(2),
                            adCmdText, adUseClient, false, t);
            return;
        }
        }
        if (cmd == 39 && (!a.has(1) || a.data[1].m_dtDataType != abi::sdt_int)) return;
        const auto column = field(a);
        if (cmd == 50 && a.has(2) && a.data[2].m_ppBin) {
            auto** output = a.data[2].m_ppBin;
            edk::host::free(*output);
            *output = nullptr;
        }
        if (!column) {
            if (cmd == 26 && a.has(2)) replace_text(a.data[2].m_ppText, L"");
            if (cmd >= 40 && cmd <= 42 && a.has(1)) {
                const auto type = a.data[1].m_dtDataType;
                if (type == abi::sdt_text || numeric_selector(type)) r.m_int = -1;
            }
            return;
        }
        long n{};
        switch (cmd) {
        case 20: case 21: case 22: case 23: case 24: case 25: case 49: case 51:
            r.m_bool = write(cmd, *column.Get(), a); break;
        case 26: case 27: case 28: case 29: case 30: case 31: case 50: case 52:
            r.m_bool = read(cmd, *column.Get(), a); break;
        case 39: {
            Bstr name;
            if (SUCCEEDED(column->get_Name(&name.value))) r.m_pText = edk::host::clone_text(edk::os::from_wide(name.view()));
            break;
        }
        case 40: if (SUCCEEDED(column->get_Attributes(&n))) r.m_int = n; else r.m_int = -1; break;
        case 41: if (SUCCEEDED(column->get_DefinedSize(&n))) r.m_int = n; else r.m_int = -1; break;
        case 42: if (SUCCEEDED(column->get_ActualSize(&n))) r.m_int = n; else r.m_int = -1; break;
        case 43: {
            DataTypeEnum kind = adEmpty;
            if (SUCCEEDED(column->get_Type(&kind))) r.m_int = kind;
            break;
        }
        case 44: {
            Var data;
            if (SUCCEEDED(column->get_Value(&data.value))) r.m_bool = data.value.vt == VT_NULL;
            break;
        }
        }
    }
    abi::bool_t property(int idx, abi::unit_property_value& value) override {
        if (!init()) return false;
        long integer{};
        PositionEnum position = adPosUnknown;
        switch (idx) {
        case 0: value.m_bool = is_open(ado); return true;
        case 1: {
            constexpr std::array<long, 17> statuses{1, 2, 4, 8, 16, 64, 128, 256, 1024,
                2048, 4096, 8192, 16384, 32768, 65536, 131072, 262144};
            if (!is_open(ado) || FAILED(ado->get_Status(&integer))) return false;
            const auto at = std::ranges::find(statuses, integer);
            value.m_int = at == statuses.end() ? 0 : static_cast<int>(at - statuses.begin()) + 1;
            return true;
        }
        case 2: value.m_int = SUCCEEDED(ado->get_RecordCount(&integer)) ? integer : -1; return true;
        case 3: {
            const auto all = fields();
            value.m_int = all && SUCCEEDED(all->get_Count(&integer)) ? integer : 0;
            return true;
        }
        case 4: case 5: value.m_bool = at_end(idx == 5); return true;
        case 6:
            ado->get_AbsolutePosition(&position);
            value.m_int = static_cast<int>(position) - 1;
            return true;
        default: return false;
        }
    }
};

template<class T>
abi::hunit_t EDK_WINAPI create(abi::byte_t*, int, abi::dword_t style, abi::handle_t parent, std::uint32_t id,
    abi::handle_t, int x, int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return native::create(native::make<T>, nullptr, 0, style, static_cast<HWND>(parent), id,
                          x, y, w, h, form, unit, design != FALSE);
}

abi::bool_t EDK_WINAPI get_property(abi::hunit_t unit, int index, abi::unit_property_value* result) {
    if (!result) return FALSE;
    try {
        const auto state = std::dynamic_pointer_cast<DatabaseUnit>(native::find(native::window_of(unit)));
        return state ? state->property(index, *result) : FALSE;
    } catch (const std::exception&) {
        return FALSE;
    }
}

template<class T>
abi::pfn_interface_t unit_interface(abi::InterfaceId id) {
    switch (id) {
    case abi::InterfaceId::CreateUnit: return reinterpret_cast<abi::pfn_interface_t>(&create<T>);
    case abi::InterfaceId::GetPropertyData: return reinterpret_cast<abi::pfn_interface_t>(&get_property);
    default: return nullptr;
    }
}
}

abi::pfn_interface_t EDK_WINAPI Type0::GetInterface(abi::InterfaceId id) { return unit_interface<Connection>(id); }
abi::pfn_interface_t EDK_WINAPI Type1::GetInterface(abi::InterfaceId id) { return unit_interface<Recordset>(id); }

void execute(int cmd, Result* result, int argc, Result* args) noexcept {
    Result ignored{};
    if (!result) result = &ignored;
    *result = {};
    try {
        const Arg a{args, argc};
        if (const auto unit = a.unit<DatabaseUnit>()) unit->run(cmd, *result, a);
    } catch (const std::exception&) {
        *result = {};
    }
}
} // namespace support_components

extern "C" abi::pfn_interface_t EDK_WINAPI edb_GetInterface_DBConnection(abi::InterfaceId id) {
    return support_components::Type0::GetInterface(id);
}
extern "C" abi::pfn_interface_t EDK_WINAPI edb_GetInterface_RecordSet(abi::InterfaceId id) {
    return support_components::Type1::GetInterface(id);
}

