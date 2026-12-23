#include "components.hpp"
#include "arguments.hpp"

#include <ole2.h>
#include <oleauto.h>
#include <adoint.h>
#include <filesystem>
#include <cfloat>
#include <cwctype>
#include <wrl/client.h>

namespace support_components {
namespace {
namespace native = EdbNative;
using Microsoft::WRL::ComPtr;
using Arg = native::Arguments;
using Result = abi::mdata_inf;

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
    virtual void run(int command, Result& result, const Arg& args) = 0;
    virtual abi::bool_t property(int index, abi::unit_property_value& value) = 0;
    PCWSTR title;
    Apartment apartment;
};

struct Connection final : DatabaseUnit {
    Connection() : DatabaseUnit(L"数据库连接") {}
    ComPtr<_Connection> ado;
    std::string error, provider, version;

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
    bool open(std::wstring_view connection) {
        if (!init()) return false;
        if (is_open(ado) && !succeeded(ado->Close())) return false;
        Bstr text(connection);
        if (!succeeded(ado->Open(text.value, nullptr, nullptr, adOptionUnspecified))) return false;
        error.clear();
        return true;
    }
    bool access(std::wstring_view filename, std::wstring_view password) {
        if (filename.empty()) return false;
        const auto path = std::filesystem::path(filename);
        auto ext = path.extension().wstring();
        std::ranges::transform(ext, ext.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
        const auto suffix = L";Data Source=" + quote(filename) + L";Jet OLEDB:Database Password=" + quote(password);
#ifndef _WIN64
        if (ext != L".accdb")
            return open(L"Provider=Microsoft.Jet.OLEDB.4.0" + suffix);
#endif
        if (open(L"Provider=Microsoft.ACE.OLEDB.16.0" + suffix)) return true;
        return open(L"Provider=Microsoft.ACE.OLEDB.12.0" + suffix);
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
        if (is_open(ado) && !succeeded(ado->Close())) return false;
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

    bool init() { return ado || (apartment.usable() && SUCCEEDED(create_ado(L"ADODB.Recordset", ado))); }

    bool close() {
        if (is_open(ado) && FAILED(ado->Close())) return false;
        table.clear();
        criteria.clear();
        VariantClear(&bookmark.value);
        return true;
    }
    bool open(std::wstring input, int command, int cursor, std::wstring table_name = {}) {
        if (cursor < adUseNone || cursor > adUseClient) return false;
        const auto db = connection.lock();
        if (!db || !db->init() || !is_open(db->ado) || !init()) return false;
        if (!input.empty()) source = std::move(input);
        if (source.empty() || !close()) return false;
        if (command != adCmdTable && FAILED(ado->put_CursorLocation(static_cast<CursorLocationEnum>(cursor))))
            return false;
        Var str, ref;
        str.text(source);
        ref.dispatch(db->ado.Get());
        if (FAILED(ado->Open(str.value, ref.value, adOpenStatic, adLockOptimistic, command))) return false;
        table = command == adCmdTable ? source : std::move(table_name);
        return true;
    }
    bool remove(int how) {
        if (how == adAffectCurrent) {
            if (FAILED(ado->Delete(adAffectCurrent))) return false;
            Var missing;
            missing.missing();
            ado->Update(missing.value, missing.value);
            return true;
        }
        if (how != adAffectAll || table.empty()) return false;
        const auto db = connection.lock();
        if (!db || !db->sql(L"delete from " + table) || FAILED(ado->Requery(adOptionUnspecified))) return false;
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
        if (search != adSearchForward && search != adSearchBackward) return false;
        if (!text.empty()) criteria = std::move(text);
        if (criteria.empty()) return false;
        const auto selected = static_cast<SearchDirectionEnum>(search);
        Var current;
        current.missing();
        Bstr pattern(criteria);
        if (FAILED(ado->Find(pattern.value, 0, selected, current.value)) ||
            at_end(true) || at_end(false)) return false;
        direction = selected;
        VariantClear(&bookmark.value);
        ado->get_Bookmark(&bookmark.value);
        return true;
    }
    bool find_next() {
        if (criteria.empty()) return false;
        Bstr pattern(criteria);
        Var missing;
        missing.missing();
        const auto start = bookmark.value.vt == VT_EMPTY ? missing.value : bookmark.value;
        if (FAILED(ado->Find(pattern.value, 1, direction, start)) || at_end(true) || at_end(false)) return false;
        VariantClear(&bookmark.value);
        ado->get_Bookmark(&bookmark.value);
        return true;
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
            if (cmd == 23 && kind != adSmallInt && kind != adInteger && kind != adUnsignedTinyInt &&
                kind != adBigInt) return false;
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
            if ((kind == adSmallInt || kind == adInteger || kind == adUnsignedTinyInt || kind == adBigInt) &&
                as(VT_I4)) {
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
        Var missing;
        missing.missing();
        const auto text = [&] (int arg) { return edk::os::to_wide(a.text(arg)); };
        switch (cmd) {
        case 12: {
            const auto db = a.unit<Connection>(1);
            if (db) {
                connection = db;
                r.m_bool = TRUE;
            }
            return;
        }
        case 13:
            if (const auto db = connection.lock()) r.m_unit = {db->id.form, db->id.unit};
            return;
        case 14: r.m_bool = open(text(1), a.integer(2), a.integer(3, adUseClient)); return;
        case 15: r.m_bool = open(L"select * from " + text(1) + L" order by " + text(2), adCmdText, adUseClient, text(1)); return;
        case 16: close(); return;
        case 17: r.m_bool = SUCCEEDED(ado->AddNew(missing.value, missing.value)); return;
        case 18: r.m_bool = SUCCEEDED(ado->Update(missing.value, missing.value)); return;
        case 19: r.m_bool = remove(a.integer(1)); return;
        case 32: r.m_bool = save(text(1), adPersistXML); return;
        case 33: r.m_bool = save(text(1), adPersistADTG); return;
        case 34: r.m_bool = SUCCEEDED(ado->MoveFirst()); return;
        case 35: r.m_bool = SUCCEEDED(ado->MoveLast()); return;
        case 36: r.m_bool = SUCCEEDED(ado->MoveNext()); return;
        case 37: r.m_bool = SUCCEEDED(ado->MovePrevious()); return;
        case 38: {
            Var start;
            start.integer(adBookmarkFirst);
            r.m_bool = SUCCEEDED(ado->Move(a.integer(1), start.value));
            return;
        }
        case 45: r.m_bool = find(text(1), a.integer(2)); return;
        case 46: r.m_bool = find_next(); return;
        case 47: {
            Var filter;
            filter.text(text(1));
            r.m_bool = SUCCEEDED(ado->put_Filter(filter.value));
            return;
        }
        case 48: r.m_bool = open(L"select * from " + text(1) + L" where " + text(2), adCmdText, adUseClient, text(1)); return;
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
            if (FAILED(ado->get_Status(&integer))) return false;
            const auto at = std::ranges::find(statuses, integer);
            // The legacy status getter returns the code directly through the callback.
            return at == statuses.end() ? 0 : static_cast<int>(at - statuses.begin()) + 1;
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

