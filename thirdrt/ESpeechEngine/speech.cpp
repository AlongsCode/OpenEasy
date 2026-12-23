#include "components.hpp"
#include "arguments.hpp"

#include <atomic>
#include <cwctype>
#include <filesystem>
#include <sapi.h>
#include <unordered_map>
#include <wrl/client.h>

namespace support_components {
namespace {
namespace native = ESpeechNative;
using Microsoft::WRL::ComPtr;
using Arg = native::Arguments;
using Result = abi::mdata_inf;

struct Apartment {
    HRESULT status = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() { if (SUCCEEDED(status)) CoUninitialize(); }
    bool usable() const { return SUCCEEDED(status) || status == RPC_E_CHANGED_MODE; }
};

template<class T>
HRESULT create_com(REFCLSID clsid, ComPtr<T>& result) {
    return CoCreateInstance(clsid, nullptr, CLSCTX_ALL, IID_PPV_ARGS(result.ReleaseAndGetAddressOf()));
}

template<class T>
using CoMemory = std::unique_ptr<T, decltype(&CoTaskMemFree)>;

struct SpeechEvent {
    SPEVENT value{};
    ~SpeechEvent() { clear(); }
    void clear() {
        auto& e = value;
        if (e.lParam) {
            if (e.elParamType == SPET_LPARAM_IS_TOKEN || e.elParamType == SPET_LPARAM_IS_OBJECT)
                reinterpret_cast<IUnknown*>(e.lParam)->Release();
            else if (e.elParamType == SPET_LPARAM_IS_POINTER || e.elParamType == SPET_LPARAM_IS_STRING)
                CoTaskMemFree(reinterpret_cast<void*>(e.lParam));
        }
        e = {};
    }
    bool next(ISpEventSource& source) {
        clear();
        return source.GetEvents(1, &value, nullptr) == S_OK;
    }
};

ComPtr<IEnumSpObjectTokens> tokens(PCWSTR category, PCWSTR attributes = nullptr) {
    ComPtr<ISpObjectTokenCategory> cat;
    ComPtr<IEnumSpObjectTokens> result;
    if (SUCCEEDED(create_com(CLSID_SpObjectTokenCategory, cat)) && SUCCEEDED(cat->SetId(category, FALSE)))
        cat->EnumTokens(attributes, nullptr, &result);
    return result;
}

ComPtr<ISpObjectToken> default_audio_token() {
    ComPtr<ISpObjectTokenCategory> category;
    ComPtr<ISpObjectToken> result;
    if (SUCCEEDED(create_com(CLSID_SpObjectTokenCategory, category)) &&
        SUCCEEDED(category->SetId(SPCAT_AUDIOIN, FALSE))) {
        WCHAR* id{};
        if (SUCCEEDED(category->GetDefaultTokenId(&id))) {
            CoMemory<WCHAR> owner(id, CoTaskMemFree);
            if (SUCCEEDED(create_com(CLSID_SpObjectToken, result)) &&
                SUCCEEDED(result->SetId(nullptr, id, FALSE))) return result;
        }
    }
    const auto devices = tokens(SPCAT_AUDIOIN);
    result.Reset();
    if (devices) devices->Next(1, &result, nullptr);
    return result;
}

std::wstring description(ISpObjectToken& token) {
    WCHAR* text{};
    if (FAILED(token.GetStringValue(nullptr, &text))) return {};
    CoMemory<WCHAR> owner(text, CoTaskMemFree);
    return text ? text : L"";
}

bool choose_voice(ISpVoice& voice, std::optional<std::wstring_view> wanted) {
    const auto choices = tokens(SPCAT_VOICES);
    if (!choices) return false;
    ComPtr<ISpObjectToken> token;
    while (choices->Next(1, token.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
        auto name = description(*token.Get());
        if (!wanted) {
            std::ranges::transform(name, name.begin(), [](wchar_t c) { return std::towlower(c); });
            if (name.find(L"chinese") == name.npos && name.find(L"中文") == name.npos) continue;
        } else if (name != *wanted) continue;
        return SUCCEEDED(voice.SetVoice(token.Get()));
    }
    return false;
}

std::vector<std::string> list_voices() {
    const auto choices = tokens(SPCAT_VOICES);
    std::vector<std::string> names;
    if (!choices) return names;
    ComPtr<ISpObjectToken> token;
    while (choices->Next(1, token.ReleaseAndGetAddressOf(), nullptr) == S_OK)
        names.push_back(edk::os::from_wide(description(*token.Get())));
    return names;
}

HRESULT speak(ISpVoice& voice, int mode, std::wstring_view text, DWORD flags) {
    switch (mode) {
    case 0: break;
    case 1: flags |= SPF_IS_FILENAME; break;
    case 2: flags |= SPF_IS_XML; break;
    case 3: return S_OK; // The original accepts this value without queuing text.
    default: return E_INVALIDARG;
    }
    const std::wstring data(text);
    return voice.Speak(data.c_str(), flags, nullptr);
}

struct Voice final : std::enable_shared_from_this<Voice> {
    Apartment apartment;
    ComPtr<ISpVoice> engine;
    HWND feedback{};
    bool closed{};

    ~Voice() { close(); }
    static void CALLBACK notify(WPARAM self, LPARAM) {
        auto state = reinterpret_cast<Voice*>(self)->weak_from_this().lock();
        if (!state || state->closed) return;
        SpeechEvent event;
        while (!state->closed && event.next(*state->engine.Get())) {
            const auto id = event.value.eEventId;
            if (IsWindow(state->feedback) && (id == SPEI_START_INPUT_STREAM || id == SPEI_END_INPUT_STREAM))
                SendMessageW(state->feedback, WM_APP + 0x75, id, 0);
        }
    }
    bool open() {
        if (!apartment.usable() || FAILED(create_com(CLSID_SpVoice, engine))) return false;
        const auto mask = SPFEI(SPEI_START_INPUT_STREAM) | SPFEI(SPEI_END_INPUT_STREAM);
        engine->SetInterest(mask, mask);
        engine->SetNotifyCallbackFunction(notify, reinterpret_cast<WPARAM>(this), 0);
        choose_voice(*engine.Get(), {});
        return true;
    }
    void close() noexcept {
        if (closed) return;
        closed = true;
        if (engine) engine->SetNotifySink(nullptr);
    }
    bool wave(int mode, std::wstring_view data, std::wstring_view filename) {
        if (mode < 0 || mode > 3 || filename.empty()) return false;
        ComPtr<ISpStreamFormat> previous;
        if (FAILED(engine->GetOutputStream(&previous)) || !previous) return false;
        GUID format_id{};
        WAVEFORMATEX* wave_format{};
        if (FAILED(previous->GetFormat(&format_id, &wave_format))) return false;
        CoMemory<WAVEFORMATEX> format(wave_format, CoTaskMemFree);

        const auto path = std::filesystem::absolute(std::filesystem::path(filename));
        wchar_t temp[MAX_PATH]{};
        if (!GetTempFileNameW(path.parent_path().c_str(), L"esp", 0, temp)) return false;
        ComPtr<ISpStream> file;
        bool ok = SUCCEEDED(create_com(CLSID_SpStream, file)) &&
                  SUCCEEDED(file->BindToFile(temp, SPFM_CREATE_ALWAYS, &format_id, wave_format, 0));
        if (ok && SUCCEEDED(engine->SetOutput(file.Get(), TRUE))) {
            try {
                ok = SUCCEEDED(speak(*engine.Get(), mode, data, SPF_DEFAULT));
            } catch (...) {
                engine->SetOutput(previous.Get(), TRUE);
                file->Close();
                DeleteFileW(temp);
                throw;
            }
            ok = SUCCEEDED(engine->SetOutput(previous.Get(), TRUE)) && ok;
        } else {
            ok = false;
        }
        if (file) file->Close();
        file.Reset();
        if (ok && MoveFileExW(temp, path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        DeleteFileW(temp);
        return false;
    }
};

// The original record carries two 32-bit fields. Keep the first field as a
// handle and leave the obsolete second field unused on both architectures.
using VoiceId = std::uint32_t;
std::atomic<VoiceId> next_voice{};
thread_local std::unordered_map<VoiceId, std::shared_ptr<Voice>> voices;

std::shared_ptr<Voice> find_voice(const void* record) {
    VoiceId id{};
    std::memcpy(&id, record, sizeof(id));
    const auto it = voices.find(id);
    return it == voices.end() ? nullptr : it->second;
}
bool open_voice(void* record) {
    if (find_voice(record)) return true;
    auto voice = std::make_shared<Voice>();
    if (!voice->open()) return false;
    VoiceId id{};
    do { id = ++next_voice; } while (!id || voices.contains(id));
    voices.emplace(id, std::move(voice));
    std::memcpy(record, &id, sizeof(id));
    return true;
}
void close_voice(void* record) {
    VoiceId id{};
    std::memcpy(&id, record, sizeof(id));
    std::memset(record, 0, sizeof(id));
    const auto owned = voices.extract(id);
    if (owned) owned.mapped()->close();
}

constexpr UINT recog_event = WM_APP;

struct RecognitionSession {
    Apartment apartment;
    ComPtr<ISpRecognizer> recognizer;
    ComPtr<ISpRecoContext> context;
    ComPtr<ISpRecoGrammar> dictation, commands;

    ~RecognitionSession() {
        if (context) {
            context->SetContextState(SPCS_DISABLED);
            context->SetNotifySink(nullptr);
        }
    }
    bool start(HWND target, int lang, bool local, IUnknown* input = nullptr) {
        if (!apartment.usable() || FAILED(create_com(local ? CLSID_SpInprocRecognizer : CLSID_SpSharedRecognizer,
                                                     recognizer))) return false;
        const auto choices = tokens(SPCAT_RECOGNIZERS, lang == 0 ? L"Language=804" : L"Language=409");
        ComPtr<ISpObjectToken> selection;
        if (choices && choices->Next(1, &selection, nullptr) == S_OK)
            recognizer->SetRecognizer(selection.Get());
        if (local) {
            ComPtr<ISpAudio> audio;
            if (!input) {
                const auto device = default_audio_token();
                if (!device || FAILED(device->CreateInstance(nullptr, CLSCTX_ALL, IID_PPV_ARGS(&audio))))
                    return false;
                input = audio.Get();
            }
            if (FAILED(recognizer->SetInput(input, TRUE))) return false;
        }
        const auto mask = SPFEI(SPEI_RECOGNITION);
        return SUCCEEDED(recognizer->CreateRecoContext(&context)) &&
            SUCCEEDED(context->SetNotifyWindowMessage(target, recog_event, 0, 0)) &&
            SUCCEEDED(context->SetInterest(mask, mask)) &&
            SUCCEEDED(context->CreateGrammar(0, &dictation)) &&
            SUCCEEDED(dictation->LoadDictation(nullptr, SPLO_STATIC)) &&
            SUCCEEDED(dictation->SetDictationState(SPRS_ACTIVE)) &&
            SUCCEEDED(recognizer->SetRecoState(SPRST_ACTIVE));
    }
    bool add_words(void* array) {
        if (!array) return false;
        std::int32_t shape[2]{};
        std::memcpy(shape, array, sizeof(shape));
        if (shape[0] != 1 || shape[1] < 0) return false;
        const auto words = reinterpret_cast<char* const*>(static_cast<const abi::byte_t*>(array) + sizeof(shape));
        ComPtr<ISpRecoGrammar> grammar;
        SPSTATEHANDLE rule{};
        constexpr auto name = L"DynRule";
        if (FAILED(context->CreateGrammar(101, &grammar)) ||
            FAILED(grammar->GetRule(name, 0, SPRAF_TopLevel | SPRAF_Dynamic, TRUE, &rule))) return false;
        for (int i = 0; i < shape[1]; ++i) {
            if (!words[i] || !*words[i]) continue;
            const auto word = edk::os::to_wide(words[i]);
            if (FAILED(grammar->AddWordTransition(rule, nullptr, word.c_str(), L" ", SPWT_LEXICAL, 1.0f, nullptr)))
                return false;
        }
        if (FAILED(grammar->Commit(0)) || FAILED(grammar->SetRuleState(name, nullptr, SPRS_ACTIVE))) return false;
        commands = std::move(grammar);
        return true;
    }
};

struct Reco final : native::Unit {
    Reco() : Unit({}) {}
    std::shared_ptr<RecognitionSession> session;
    LPCWSTR window_class() const override { return L"STATIC"; }
    DWORD style() override { return WS_BORDER | SS_CENTER | SS_CENTERIMAGE; }
    void apply(int) override { SetWindowTextW(window, L"语音识别"); }
    void archive(edk::archive_reader*, edk::archive_writer*) override {}
    void convert(abi::pfn_cnv_t, intptr_t) override {}

    bool start(int lang, int scope) {
        if (session || lang < 0 || lang > 1 || scope < 0 || scope > 1) return false;
        auto new_session = std::make_shared<RecognitionSession>();
        if (!new_session->start(window, lang, scope == 1) || !IsWindow(window)) return false;
        session = std::move(new_session);
        return true;
    }
    native::Reply message(UINT msg, WPARAM, LPARAM) override {
        if (msg == WM_NCDESTROY) {
            session.reset();
            return {};
        }
        if (msg != recog_event) return {};
        auto current = session;
        SpeechEvent event;
        while (current && session == current && event.next(*current->context.Get())) {
            if (event.value.eEventId != SPEI_RECOGNITION || !event.value.lParam || !ready || id.design) continue;
            WCHAR* value{};
            auto* phrase = reinterpret_cast<ISpRecoResult*>(event.value.lParam);
            phrase->GetText(SP_GETWHOLEPHRASE, SP_GETWHOLEPHRASE, TRUE, &value, nullptr);
            CoMemory<WCHAR> wide(value, CoTaskMemFree);
            auto* utf8 = edk::host::clone_text(value ? edk::os::from_wide(value) : std::string{});
            event.clear();
            abi::event_notify2 notice{};
            notice.m_dwFormId = id.form;
            notice.m_dwUnitId = id.unit;
            notice.m_nEventIndex = 0;
            notice.m_nArgCount = 1;
            notice.m_arg[0].m_dwState = abi::EventArgValueFlag::IsPointer;
            notice.m_arg[0].m_inf.m_dtDataType = abi::sdt_text;
            notice.m_arg[0].m_inf.m_ppText = &utf8;
            edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&notice));
            edk::host::free(utf8);
        }
        return 0;
    }
};

abi::hunit_t EDK_WINAPI create_reco(abi::byte_t*, int, abi::dword_t style, abi::handle_t parent,
    std::uint32_t id, abi::handle_t, int x, int y, int w, int h, abi::dword_t form, abi::dword_t unit,
    abi::handle_t, abi::bool_t design) {
    return native::create(native::make<Reco>, nullptr, 0, style, static_cast<HWND>(parent), id,
                          x, y, w, h, form, unit, design != FALSE);
}
}

abi::pfn_interface_t EDK_WINAPI Type1::GetInterface(abi::InterfaceId id) {
    return id == abi::InterfaceId::CreateUnit ? reinterpret_cast<abi::pfn_interface_t>(&create_reco) : nullptr;
}

void execute(int command, Result* result, int argc, Result* args) noexcept {
    Result ignored{};
    if (!result) result = &ignored;
    *result = {};
    if (!args || argc < 1) return;
    const Arg a{args, argc};
    try {
        if (command >= 11 && command <= 14) {
            const auto unit = a.unit<Reco>();
            if (!unit) return;
            const auto session = unit->session;
            switch (command) {
            case 11:
                result->m_bool = argc >= 3 && unit->start(a.integer(1), a.integer(2));
                break;
            case 12:
                if (session) {
                    unit->session.reset();
                    result->m_bool = TRUE;
                }
                break;
            case 13:
                result->m_bool = session && SUCCEEDED(session->recognizer->DisplayUI(unit->owner, nullptr,
                                                                                     L"UserTraining", nullptr, 0));
                break;
            case 14: result->m_bool = session && a.has(1) && session->add_words(args[1].m_pAryData); break;
            }
            return;
        }
        if (command == 9 && !args[0].m_pCompoundData) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }
        auto* record = args[0].m_pCompoundData;
        if (!record) return;
        switch (command) {
        case 0: open_voice(record); return;
        case 1: close_voice(record); return;
        case 16: close_voice(record); result->m_bool = open_voice(record); return;
        }
        auto state = find_voice(record);
        if (command == 15) {
            result->m_bool = state != nullptr;
            return;
        }
        if (command == 9) {
            result->m_pAryData = state ? edk::make_text_ary(list_voices()) : edk::make_empty_ary();
            return;
        }
        if (!state) return;
        auto& voice = *state->engine.Get();
        const int value = a.integer(1);
        switch (command) {
        case 2: {
            if (argc < 3 || value < 0 || value > 3) break;
            if (const auto label = a.hwnd(4)) state->feedback = label;
            const auto hr = speak(voice, value, edk::os::to_wide(a.text(2)), SPF_ASYNC);
            const auto timeout = a.integer(3);
            if (!state->closed && timeout) voice.WaitUntilDone(timeout < 0 ? INFINITE : static_cast<ULONG>(timeout));
            result->m_bool = SUCCEEDED(hr);
            break;
        }
        case 3:
            result->m_bool = argc >= 4 &&
                state->wave(value, edk::os::to_wide(a.text(2)), edk::os::to_wide(a.text(3)));
            break;
        case 4: result->m_bool = SUCCEEDED(voice.Speak(nullptr, SPF_PURGEBEFORESPEAK, nullptr)); break;
        case 5: result->m_bool = SUCCEEDED(voice.Pause()); break;
        case 6: result->m_bool = SUCCEEDED(voice.Resume()); break;
        case 7: result->m_bool = argc >= 2 && value >= 0 && value <= 100 &&
                                 SUCCEEDED(voice.SetVolume(static_cast<USHORT>(value))); break;
        case 8: result->m_bool = argc >= 2 && value >= -10 && value <= 10 && SUCCEEDED(voice.SetRate(value)); break;
        case 10: result->m_bool = argc >= 2 && choose_voice(voice, edk::os::to_wide(a.text(1))); break;
        }
    } catch (const std::exception&) {
        *result = {};
    }
}
} // namespace support_components

extern "C" abi::pfn_interface_t EDK_WINAPI espeechengine_GetInterface_ESpeechReco(abi::InterfaceId id) {
    return support_components::Type1::GetInterface(id);
}
