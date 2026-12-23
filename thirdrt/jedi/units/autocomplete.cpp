#include "units.hpp"
#include <shldisp.h>
#include <shlguid.h>
#include <atomic>

namespace jedi {
namespace {
using Suggestions = std::vector<std::wstring>;

class StringEnum final : public IEnumString {
  public:
    explicit StringEnum(std::shared_ptr<Suggestions> values, size_t offset = 0)
        : values_(std::move(values)), offset_(offset) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **result) override {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (id != IID_IUnknown && id != IID_IEnumString)
            return E_NOINTERFACE;
        *result = static_cast<IEnumString *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto remaining = --refs_;
        if (!remaining)
            delete this;
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE Next(ULONG count, wchar_t **result, ULONG *copied) override {
        if (!result || (!copied && count != 1))
            return E_POINTER;
        ULONG actual = 0;
        while (actual < count && offset_ < values_->size()) {
            const auto &value = values_->at(offset_);
            auto bytes = (value.size() + 1) * sizeof(wchar_t);
            auto copy = static_cast<wchar_t *>(CoTaskMemAlloc(bytes));
            if (!copy) {
                for (ULONG i = 0; i < actual; ++i)
                    CoTaskMemFree(result[i]);
                offset_ -= actual;
                if (copied)
                    *copied = 0;
                return E_OUTOFMEMORY;
            }
            std::memcpy(copy, value.c_str(), bytes);
            result[actual++] = copy;
            ++offset_;
        }
        if (copied)
            *copied = actual;
        return actual == count ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG count) override {
        offset_ = std::min(offset_, values_->size());
        auto advance = std::min(values_->size() - offset_, static_cast<size_t>(count));
        offset_ += advance;
        return advance == count ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Reset() override {
        offset_ = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(IEnumString **result) override {
        if (!result)
            return E_POINTER;
        *result = new (std::nothrow) StringEnum(values_, offset_);
        return *result ? S_OK : E_OUTOFMEMORY;
    }

  private:
    std::atomic<ULONG> refs_{1};
    std::shared_ptr<Suggestions> values_;
    size_t offset_{};
};

Suggestions split(std::wstring_view value) {
    Suggestions result;
    while (!value.empty()) {
        auto end = value.find_first_of(L"\r\n");
        if (end != 0)
            result.emplace_back(value.substr(0, end));
        if (end == std::wstring_view::npos)
            break;
        value.remove_prefix(end + (value.substr(end, 2) == L"\r\n" ? 2 : 1));
    }
    return result;
}
} // namespace

struct AutoComplete {
    std::shared_ptr<Suggestions> values = std::make_shared<Suggestions>();
    IAutoComplete2 *instance{};
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    explicit AutoComplete(HWND editor) {
        if (FAILED(apartment) && apartment != RPC_E_CHANGED_MODE)
            return;
        if (FAILED(
                CoCreateInstance(CLSID_AutoComplete, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&instance))))
            return;
        auto source = new (std::nothrow) StringEnum(values);
        if (!source || FAILED(instance->Init(editor, source, nullptr, nullptr))) {
            instance->Release();
            instance = nullptr;
        }
        if (source)
            source->Release();
    }
    ~AutoComplete() {
        if (instance) {
            instance->Enable(FALSE);
            instance->Release();
        }
        if (SUCCEEDED(apartment))
            CoUninitialize();
    }
};

ButtonEdit::~ButtonEdit() = default;

void ButtonEdit::update_combo_completion() {
    using P = ComboEdit::Property;
    auto options = (num(P::Suggest) ? ACO_AUTOSUGGEST : 0) | (num(P::Append) ? ACO_AUTOAPPEND : 0) |
                   (num(P::Search) ? ACO_SEARCH : 0) | (num(P::FilterPrefixes) ? ACO_FILTERPREFIXES : 0) |
                   (num(P::KeyDrops) ? ACO_UPDOWNKEYDROPSLIST : 0);
    if (!options || str(P::Items).empty()) {
        if (completion && completion->instance)
            completion->instance->Enable(FALSE);
        return;
    }
    if (!completion)
        completion = std::make_shared<AutoComplete>(editor);
    if (completion->instance) {
        *completion->values = split(edk::os::to_wide(str(P::Items)));
        completion->instance->SetOptions(options);
        completion->instance->Enable(TRUE);
    }
}
} // namespace jedi
