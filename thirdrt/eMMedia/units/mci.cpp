#include "component.hpp"
#include <Digitalv.h>
#include <atomic>
#include <cwctype>
#include <format>

namespace support_components {
namespace {
struct Mci : Component {
    explicit Mci(PCWSTR caption) : Component(caption), alias(L"easy_media" + std::to_wstring(++next)) {}
    ~Mci() override { command(L"close"); }

    bool send(std::wstring_view verb, std::wstring_view rest, std::span<wchar_t> result = {}) const {
        const auto line = std::format(L"{} {} {}", verb, alias, rest);
        return mciSendStringW(line.c_str(), result.data(), static_cast<UINT>(result.size()), nullptr) == 0;
    }
    bool command(std::wstring_view verb, std::wstring_view rest = {}) const {
        return send(verb, rest);
    }
    std::optional<std::wstring> status(std::wstring_view item) const {
        wchar_t result[256]{};
        if (!send(L"status", item, result)) return {};
        return result;
    }
    int number(std::wstring_view item, int fallback = 0) const {
        const auto value = status(item);
        return value ? _wtoi(value->c_str()) : fallback;
    }
    int mode(bool cd = false) const {
        const auto value = status(cd ? L"mode wait" : L"mode");
        if (!value) return 0;
        if (*value == L"playing") return 1;
        if (*value == L"stopped") return 2;
        if (*value == (cd ? L"open" : L"paused")) return 3;
        return 0;
    }
    std::wstring alias;
    static inline std::atomic<unsigned> next{};
};

struct Media final : Mci {
    Media() : Mci(L"媒体播放") {}

    HWND target{};
    bool paused{};

    bool set_window(HWND value) {
        target = value;
        const auto handle = reinterpret_cast<UINT_PTR>(value);
        return command(L"window", std::format(L"handle {}", handle));
    }
    UINT_PTR get_window() const {
        const auto value = status(L"window handle");
        return value ? static_cast<UINT_PTR>(_wcstoi64(value->c_str(), nullptr, 10)) : 0;
    }
    bool open(std::string_view file) {
        command(L"close");
        const auto path = edk::os::to_wide(file);
        const auto dot = path.rfind(L'.');
        auto ext = path.substr(dot == path.npos ? 0 : dot + 1, 3);
        std::ranges::transform(ext, ext.begin(), [](wchar_t c) { return std::towlower(c); });
        PCWSTR type = L"MPEGvideo";
        if (ext == L"avi") type = L"avivideo";
        else if (ext == L"wav") type = L"waveaudio";
        else if (ext == L"cda") type = L"cdaudio";
        else if (ext == L"mid" || ext == L"rmi" || ext == L"idi") type = L"Sequencer";
        else if (std::wstring_view(L" asf wma asx ivf lsf lsx p2v wax wvx wmx wmp ").find(L" " + ext + L" ") !=
                 std::wstring_view::npos) type = L"MPEGvideo2";
        MCI_OPEN_PARMSW params{};
        params.lpstrDeviceType = type;
        params.lpstrElementName = path.c_str();
        params.lpstrAlias = alias.c_str();
        const bool ok = mciSendCommandW(0, MCI_OPEN, MCI_OPEN_TYPE | MCI_OPEN_ELEMENT | MCI_OPEN_ALIAS,
                                        reinterpret_cast<DWORD_PTR>(&params)) == 0;
        if (ok && target && ext != L"wav" && ext != L"mp3" && ext != L"cda" && ext != L"mid")
            set_window(target);
        return ok;
    }
    int length() {
        command(L"set", L"time format milliseconds");
        return number(L"length");
    }
    bool play(int from, HWND target_window) {
        paused = false;
        const bool attached = !IsWindow(target_window) || set_window(target_window);
        const bool playing = command(L"play", from == -1 ? L"" : std::format(L"from {}", from));
        return attached && playing;
    }
    bool stop() {
        if (!command(L"stop")) return false;
        command(L"seek", L"to start");
        return true;
    }
    bool set_volume(const Arg& a) {
        bool ok = false;
        for (int i = 1; i <= 2; ++i) {
            const int level = a.integer(i, -1);
            if (level >= 0 && level <= 100)
                ok = command(L"setaudio", std::format(L"{} volume to {}", i == 1 ? L"left" : L"right", level * 10)) && (i == 1 || ok);
        }
        return ok;
    }
    bool get_volume(const Arg& a) const {
        bool ok = false;
        for (int i = 1; i <= 2; ++i) {
            auto value = status(i == 1 ? L"left volume" : L"right volume");
            a.output(i, value ? _wtoi(value->c_str()) / 10 : 0);
            ok = value.has_value() && (i == 1 || ok);
        }
        return ok;
    }
    void run(int cmd, Result& r, const Arg& a) override {
        switch (cmd) {
        case 56: r.m_bool = open(a.text(1)); break;
        case 57: r.m_bool = command(L"close"); break;
        case 58: r.m_bool = get_window() != 0; break;
        case 59: r.m_int = static_cast<int>(get_window()); break;
        case 60: r.m_bool = set_window(argument_window(a, 1)); break;
        case 61: r.m_int = mode(); break;
        case 62: r.m_int = length(); break;
        case 63: r.m_int = number(L"position", -1); break;
        case 64: r.m_int = length() / 1000; break;
        case 65: r.m_int = get_window() ? number(L"frame rate") / 1000 : 0; break;
        case 66: r.m_bool = play(a.integer(1, -1), argument_window(a, 2)); break;
        case 67: {
            const bool was_paused = std::exchange(paused, !paused);
            r.m_bool = command(was_paused ? L"resume" : L"pause");
            break;
        }
        case 68: r.m_bool = stop(); break;
        case 69: return_text(r, alias); break;
        case 79: r.m_bool = set_volume(a); break;
        case 80: r.m_bool = get_volume(a); break;
        }
    }
};

int cd_time(std::wstring_view value) {
    int minute{}, second{};
    const std::wstring str(value);
    return swscanf_s(str.c_str(), L"%d:%d", &minute, &second) == 2 ? (minute * 60 + second) * 1000 : -1;
}

struct Cd final : Mci {
    Cd() : Mci(L"CD播放") {}
    std::wstring drive;

    bool open(std::wstring name) {
        command(L"close", L"wait");
        drive = std::move(name);
        if (!drive.empty() && (drive.size() != 3 || drive[1] != L':' || drive[2] != L'\\' ||
                               !iswalpha(drive[0]))) return false;
        const auto request = drive.empty() ? std::format(L"open cdaudio alias {} wait", alias)
            : std::format(L"open {} type cdaudio alias {} wait", drive, alias);
        if (mciSendStringW(request.c_str(), nullptr, 0, nullptr)) return false;
        command(L"set", L"time format msf wait");
        return true;
    }
    int time(std::wstring_view item) const {
        const auto value = status(item);
        return value ? cd_time(*value) : -1;
    }
    std::wstring track(std::wstring_view item, int n) const {
        return std::format(L"{} track {} wait", item, n);
    }
    bool stop() {
        if (!command(L"stop", L"wait")) return false;
        auto selected = drive;
        return open(std::move(selected));
    }
    void run(int cmd, Result& r, const Arg& a) override {
        switch (cmd) {
        case 38: r.m_bool = open(edk::os::to_wide(a.text(1))); break;
        case 39: command(L"stop", L"wait"); r.m_bool = command(L"close", L"wait"); break;
        case 40: {
            const int state = mode(true);
            if (state == 1 || state == 2) r.m_bool = command(L"set", L"door open wait");
            if (state == 3) {
                if (!command(L"set", L"door closed wait")) command(L"set", L"door open wait");
                r.m_bool = true;
            }
            break;
        }
        case 41: r.m_bool = command(L"set", L"door open wait"); break;
        case 42: r.m_bool = command(L"set", L"door closed wait"); break;
        case 43: r.m_bool = status(L"media present wait") == L"true"; break;
        case 44: r.m_int = mode(true); break;
        case 45: r.m_bool = command(L"play"); break;
        case 46: r.m_bool = command(L"pause", L"wait"); break;
        case 47: r.m_bool = command(L"resume", L"wait") || command(L"play"); break;
        case 48: r.m_bool = stop(); break;
        case 49: {
            const auto from = status(track(L"position", a.integer(1)));
            r.m_bool = from && command(L"play", L"from " + *from);
            break;
        }
        case 50: {
            const int seconds = a.integer(1) / 1000;
            if (seconds < 0) break;
            stop();
            r.m_bool = command(L"seek", std::format(L"to {:02}:{:02} wait", seconds / 60, seconds % 60));
            break;
        }
        case 51: {
            const int position = time(L"position"), current = number(L"current track wait", -1);
            if (position < 0 || current < 1) break;
            const int start = time(track(L"position", current));
            if (start < 0) break;
            a.output(1, current);
            a.output(2, position - start);
            r.m_bool = true;
            break;
        }
        case 52: r.m_int = number(L"number of tracks wait"); break;
        case 53: r.m_int = std::max(0, time(track(L"length", a.integer(1)))); break;
        case 54: r.m_int = std::max(0, time(L"length wait")); break;
        case 55: return_text(r, alias); break;
        case 70: r.m_int = std::max(0, time(track(L"position", a.integer(1, -1)))); break;
        }
    }
};
}

template<> abi::pfn_interface_t EDK_WINAPI Type<4>::GetInterface(abi::InterfaceId id) { return unit_interface<Cd>(id); }
template<> abi::pfn_interface_t EDK_WINAPI Type<5>::GetInterface(abi::InterfaceId id) { return unit_interface<Media>(id); }
}

extern "C" abi::pfn_interface_t EDK_WINAPI emmedia_GetInterface_CDPlay(abi::InterfaceId id) {
    return support_components::Type4::GetInterface(id);
}
extern "C" abi::pfn_interface_t EDK_WINAPI emmedia_GetInterface_MediaPlay(abi::InterfaceId id) {
    return support_components::Type5::GetInterface(id);
}

