#include "arguments.hpp"
#include "components.hpp"
#include <activscp.h>
#include <atomic>
#include <vector>
#include <wrl/client.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "comctl32.lib")
namespace support_components {
namespace {
namespace native = script_native;
using Microsoft::WRL::ComPtr;
std::string from(BSTR text) {
  return text ? edk::os::from_wide({text, SysStringLen(text)}) : std::string{};
}
struct Error {
  EXCEPINFO ex{};
  ~Error() {
    SysFreeString(ex.bstrSource);
    SysFreeString(ex.bstrDescription);
    SysFreeString(ex.bstrHelpFile);
  }
  std::string describe() {
    if (ex.pfnDeferredFillIn)
      ex.pfnDeferredFillIn(&ex);
    return from(ex.bstrDescription);
  }
};
struct Site final : IActiveScriptSite, IActiveScriptSiteInterruptPoll {
  std::atomic<ULONG> refs{1};
  std::string error;
  ULONGLONG deadline = 0;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **out) override {
    if (!out)
      return E_POINTER;
    *out = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IActiveScriptSite))
      *out = static_cast<IActiveScriptSite *>(this);
    else if (riid == __uuidof(IActiveScriptSiteInterruptPoll))
      *out = static_cast<IActiveScriptSiteInterruptPoll *>(this);
    else
      return E_NOINTERFACE;
    AddRef();
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
  ULONG STDMETHODCALLTYPE Release() override {
    auto n = --refs;
    if (!n)
      delete this;
    return n;
  }
  HRESULT STDMETHODCALLTYPE GetLCID(LCID *v) override {
    *v = LOCALE_USER_DEFAULT;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetItemInfo(LPCOLESTR, DWORD, IUnknown **,
                                        ITypeInfo **) override {
    return TYPE_E_ELEMENTNOTFOUND;
  }
  HRESULT STDMETHODCALLTYPE GetDocVersionString(BSTR *v) override {
    *v = SysAllocString(L"1");
    return *v ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE OnScriptTerminate(const VARIANT *,
                                              const EXCEPINFO *) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OnStateChange(SCRIPTSTATE) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnEnterScript() override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnLeaveScript() override { return S_OK; }
  HRESULT STDMETHODCALLTYPE OnScriptError(IActiveScriptError *info) override {
    Error e;
    DWORD ctx = 0;
    ULONG line = 0;
    LONG col = 0;
    info->GetSourcePosition(&ctx, &line, &col);
    info->GetExceptionInfo(&e.ex);
    try {
      if (error.empty())
        error = "第 " + std::to_string(line + 1) + " 行 " + e.describe();
    } catch (...) {
      return E_OUTOFMEMORY;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE QueryContinue() override {
    if (deadline && GetTickCount64() >= deadline) {
      try {
        error = "脚本超时";
      } catch (...) {
      }
      return S_FALSE;
    }
    return S_OK;
  }
};
struct Value : VARIANT {
  Value() { VariantInit(this); }
  ~Value() { VariantClear(this); }
  Value(const Value &) = delete;
  Value &operator=(const Value &) = delete;
};
bool convert(VARIANT &v, const abi::mdata_inf &x) {
  switch (x.m_dtDataType) {
  case abi::sdt_text:
    v.vt = VT_BSTR;
    v.bstrVal =
        SysAllocString(edk::os::to_wide(x.m_pText ? x.m_pText : "").c_str());
    return v.bstrVal != nullptr;
  case abi::sdt_bool:
    v.vt = VT_BOOL;
    v.boolVal = x.m_bool ? VARIANT_TRUE : VARIANT_FALSE;
    break;
  case abi::sdt_byte:
    v.vt = VT_UI1;
    v.bVal = x.m_byte;
    break;
  case abi::sdt_short:
    v.vt = VT_I2;
    v.iVal = x.m_short;
    break;
  case abi::sdt_int:
    v.vt = VT_I4;
    v.lVal = x.m_int;
    break;
  case abi::sdt_int64:
    v.vt = VT_R8;
    v.dblVal = double(x.m_int64);
    break;
  case abi::sdt_float:
    v.vt = VT_R4;
    v.fltVal = x.m_float;
    break;
  case abi::sdt_double:
    v.vt = VT_R8;
    v.dblVal = x.m_double;
    break;
  case abi::sdt_date_time:
    v.vt = VT_DATE;
    v.date = x.m_date;
    break;
  case abi::sdt_null:
    break;
  default:
    return false;
  }
  return true;
}
struct Script final : native::Unit {
  Script()
      : Unit({0, 0, 32, 32, std::string{}, 0, 0, 0, std::string{"JScript"},
              std::string{}, 10000}) {
    version = 1;
  }
  bool initialized = false;
  ComPtr<IActiveScript> engine;
  ComPtr<IActiveScriptParse> parser;
  ComPtr<Site> site;
  std::string last;
  void reset() {
    if (engine)
      engine->Close();
    parser.Reset();
    engine.Reset();
    site.Reset();
    last.clear();
    str(9).clear();
  }
  ~Script() override {
    reset();
    if (initialized)
      CoUninitialize();
  }
  LPCWSTR window_class() const override { return WC_STATICW; }
  DWORD style() override { return SS_BITMAP; }
  void archive(edk::archive_reader *in, edk::archive_writer *out) override {
    archive_version(in, out, 1);
    fields(in, out, {8, 10});
  }
  void convert(abi::pfn_cnv_t fn, intptr_t user) override {
    native::convert_string(str(8), fn, user);
  }
  void apply(int prop) override {
    if (prop == 8)
      reset();
    if (!id.design && prop == -1)
      ShowWindow(window, SW_HIDE);
  }
  HRESULT start() {
    if (parser)
      return S_OK;
    if (!initialized) {
      auto hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
      initialized = SUCCEEDED(hr);
      if (FAILED(hr) && hr != RPC_E_CHANGED_MODE)
        return hr;
    }
    CLSID cls{};
    auto hr = CLSIDFromProgID(
        edk::os::to_wide(str(8).empty() ? "JScript" : str(8)).c_str(), &cls);
    if (FAILED(hr))
      return hr;
    ComPtr<IActiveScript> active;
    hr = CoCreateInstance(cls, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&active));
    if (FAILED(hr))
      return hr;
    ComPtr<IActiveScriptParse> parse;
    site.Attach(new Site());
    if (FAILED(hr = active.As(&parse)) ||
        FAILED(hr = active->SetScriptSite(site.Get())) ||
        FAILED(hr = parse->InitNew()) ||
        FAILED(hr = active->SetScriptState(SCRIPTSTATE_CONNECTED))) {
      active->Close();
      site.Reset();
      return hr;
    }
    engine = active;
    parser = parse;
    return S_OK;
  }
  HRESULT invoke(const native::Arguments &args, std::wstring &name,
                 Value &result, Error &err) {
    ComPtr<IDispatch> dispatch;
    auto hr = engine->GetScriptDispatch(nullptr, &dispatch);
    if (FAILED(hr) || !dispatch)
      return DISP_E_UNKNOWNNAME;
    DISPID code = 0;
    auto ptr = name.data();
    hr = dispatch->GetIDsOfNames(IID_NULL, &ptr, 1, LOCALE_USER_DEFAULT, &code);
    if (FAILED(hr))
      return hr;
    int count = std::max(0, args.size - 2);
    if (count == 1 && !args.has(2))
      count = 0;
    std::vector<Value> params(count);
    static_assert(sizeof(Value) == sizeof(VARIANT));
    for (int i = 0; i < count; ++i)
      if (!support_components::convert(params[count - i - 1], args.data[i + 2]))
        return DISP_E_TYPEMISMATCH;
    DISPPARAMS p{params.data(), nullptr, static_cast<UINT>(count), 0};
    return dispatch->Invoke(code, IID_NULL, LOCALE_USER_DEFAULT,
                            DISPATCH_METHOD, &p, &result, &err.ex, nullptr);
  }
  void run(int mode, abi::mdata_inf &out, const native::Arguments &args) {
    if (mode == 2) {
      reset();
      return;
    }
    str(9).clear();
    auto hr = start();
    if (FAILED(hr)) {
      str(9) = "无法初始化脚本语言 " + str(8) + " (" + std::to_string(hr) + ")";
      return;
    }
    site->error.clear();
    site->deadline = num(10) > 0 ? GetTickCount64() + num(10) : 0;
    std::string code(args.text(1));
    if (!mode) {
      if (code.empty())
        code = last;
      else
        last = code;
    }
    auto text = edk::os::to_wide(code);
    Value result;
    Error err;
    if (mode == 3)
      hr = invoke(args, text, result, err);
    else
      hr = parser->ParseScriptText(
          text.c_str(), nullptr, nullptr, nullptr, 0, 0,
          mode == 1 ? SCRIPTTEXT_ISEXPRESSION : SCRIPTTEXT_ISVISIBLE,
          mode == 1 ? &result : nullptr, &err.ex);
    site->deadline = 0;
    if (FAILED(hr) || !site->error.empty()) {
      str(9) = site->error.empty() ? err.describe() : site->error;
      if (str(9).empty())
        str(9) = "脚本执行失败 (" + std::to_string(hr) + ")";
      return;
    }
    if (!mode) {
      out.m_bool = TRUE;
      return;
    }
    Value formatted;
    if (result.vt != VT_EMPTY && result.vt != VT_NULL &&
        SUCCEEDED(VariantChangeTypeEx(&formatted, &result, LOCALE_INVARIANT,
                                      VARIANT_ALPHABOOL, VT_BSTR)))
      out.m_pText = edk::host::clone_text(from(formatted.bstrVal));
  }
};
} // namespace
abi::hunit_t EDK_WINAPI Type0::script_Script_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent,
    std::uint32_t id, abi::handle_t, int x, int y, int w, int h,
    abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
  return native::create(native::make<Script>, data, size, style,
                        static_cast<HWND>(parent), id, x, y, w, h, form, unit,
                        design != FALSE);
}
abi::pfn_interface_t EDK_WINAPI Type0::GetInterface(abi::InterfaceId id) {
  return native::interface_for(
      id, script_Script_CreateUnit,
      reinterpret_cast<abi::pfn_interface_t>(&native::convert_for<Script>));
}
void call(int cmd, abi::mdata_inf *out, int count,
          abi::mdata_inf *data) noexcept {
  abi::mdata_inf fallback{};
  if (!out)
    out = &fallback;
  *out = {};
  native::Arguments args{data, count};
  try {
    if (auto unit = args.unit<Script>())
      unit->run(cmd, *out, args);
  } catch (...) {
    *out = {};
  }
}
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI
script_GetInterface_Script(abi::InterfaceId id) {
  return support_components::Type0::GetInterface(id);
}
