#include "component.hpp"
#include "instruments.inc"

namespace support_components {
namespace {
struct MixerControl {
    HMIXER mixer{};
    MIXERCONTROLW control{};
    DWORD channels{1};

    ~MixerControl() { close(); }
    void close() {
        if (mixer) mixerClose(std::exchange(mixer, nullptr));
    }
    HMIXEROBJ object() const { return reinterpret_cast<HMIXEROBJ>(mixer); }
    bool open(HWND window, DWORD type, DWORD kind) {
        close();
        if (!mixerGetNumDevs() || mixerOpen(&mixer, 0, reinterpret_cast<DWORD_PTR>(window), 0, CALLBACK_WINDOW))
            return false;
        MIXERLINEW line{};
        line.cbStruct = sizeof(line);
        line.dwComponentType = type == 4104 ? MIXERLINE_COMPONENTTYPE_DST_SPEAKERS : type;
        if (mixerGetLineInfoW(object(), &line, MIXER_OBJECTF_HMIXER | MIXER_GETLINEINFOF_COMPONENTTYPE)) {
            close();
            return false;
        }
        if (type == 4104) {
            for (DWORD i = 0; i < line.cConnections; ++i) {
                MIXERLINEW source{};
                source.cbStruct = sizeof(source);
                source.dwDestination = line.dwDestination;
                source.dwSource = i;
                if (!mixerGetLineInfoW(object(), &source, MIXER_OBJECTF_HMIXER | MIXER_GETLINEINFOF_SOURCE) &&
                    source.dwComponentType == type) {
                    line = source;
                    break;
                }
            }
        }
        MIXERLINECONTROLSW selection{};
        selection.cbStruct = sizeof(selection);
        selection.dwLineID = line.dwLineID;
        selection.dwControlType = kind;
        selection.cControls = 1;
        selection.cbmxctrl = sizeof(control);
        selection.pamxctrl = &control;
        control = {};
        control.cbStruct = sizeof(control);
        if (mixerGetLineControlsW(object(), &selection, MIXER_OBJECTF_HMIXER | MIXER_GETLINECONTROLSF_ONEBYTYPE)) {
            close();
            return false;
        }
        channels = control.fdwControl & MIXERCONTROL_CONTROLF_UNIFORM ? 1 : std::max<DWORD>(1, line.cChannels);
        return true;
    }
    bool values(std::vector<DWORD>& values, bool write) const {
        if (!mixer) return false;
        MIXERCONTROLDETAILS detail{};
        detail.cbStruct = sizeof(detail);
        detail.dwControlID = control.dwControlID;
        detail.cChannels = channels;
        detail.cbDetails = sizeof(DWORD);
        detail.paDetails = values.data();
        return (write ? mixerSetControlDetails(object(), &detail, MIXER_OBJECTF_HMIXER | MIXER_SETCONTROLDETAILSF_VALUE)
                      : mixerGetControlDetailsW(object(), &detail, MIXER_OBJECTF_HMIXER | MIXER_GETCONTROLDETAILSF_VALUE)) == 0;
    }
};

struct Volume final : Component {
    Volume() : Component(L"系统音量") {}
    MixerControl volume, mute;

    native::Reply message(UINT msg, WPARAM handle, LPARAM id) override {
        if (msg != MM_MIXM_CONTROL_CHANGE) return {};
        if (handle && reinterpret_cast<HMIXER>(handle) == volume.mixer &&
            static_cast<DWORD>(id) == volume.control.dwControlID) fire(0);
        if (handle && reinterpret_cast<HMIXER>(handle) == mute.mixer &&
            static_cast<DWORD>(id) == mute.control.dwControlID) fire(1);
        return 0;
    }
    void run(int cmd, Result& r, const Arg& a) override {
        const int which = a.integer(1, cmd == 1 || cmd == 2 ? 2 : 0);
        switch (cmd) {
        case 0: {
            if (which != 4 && (which < 4098 || which > 4102) && which != 4104 && which != 4106) {
                volume.close();
                mute.close();
                break;
            }
            const bool vol = volume.open(window, which, MIXERCONTROL_CONTROLTYPE_VOLUME);
            const bool mut = mute.open(window, which, MIXERCONTROL_CONTROLTYPE_MUTE);
            r.m_int = vol && mut ? 1 : vol ? -2 : mut ? -1 : 0;
            break;
        }
        case 1: r.m_bool = which == 0 ? volume.mixer != nullptr : which == 1 ? mute.mixer != nullptr
                                                                            : volume.mixer && mute.mixer;
            break;
        case 2:
            if (which != 1) volume.close();
            if (which != 0) mute.close();
            r.m_bool = true;
            break;
        case 3: {
            std::vector<DWORD> v(mute.channels);
            if (mute.values(v, false)) r.m_bool = v[0] != 0;
            break;
        }
        case 4: {
            std::vector<DWORD> v(mute.channels, which != 0);
            r.m_bool = mute.values(v, true);
            break;
        }
        case 5: r.m_uint = volume.control.Bounds.dwMaximum; break;
        case 6: r.m_uint = volume.control.Bounds.dwMinimum; break;
        case 7: {
            std::vector<DWORD> v(volume.channels);
            if (volume.values(v, false)) {
                a.output(1, static_cast<int>(v[0]));
                a.output(2, static_cast<int>(v[v.size() > 1 ? 1 : 0]));
                r.m_bool = true;
            } else r.m_int = -1;
            break;
        }
        case 8: {
            std::vector<DWORD> v(volume.channels, a.integer(2));
            v[0] = which;
            r.m_bool = volume.values(v, true);
            break;
        }
        case 9: r.m_uint = (which ? mute : volume).control.dwControlID; break;
        case 10: return_text(r, std::wstring_view((which ? mute : volume).control.szName)); break;
        }
    }
};

struct Midi final : Component {
    Midi() : Component(L"MIDI演奏") {}
    ~Midi() override { close(); }
    HMIDIOUT device{};
    std::array<int, 16> programs{1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};

    void close() {
        if (!device) return;
        midiOutReset(device);
        midiOutClose(std::exchange(device, nullptr));
    }
    void short_message(unsigned status, unsigned channel, unsigned value, unsigned velocity) {
        if (device) midiOutShortMsg(device, (status | channel) | (value << 8) | (velocity << 16));
    }
    void run(int cmd, Result& r, const Arg& a) override {
        const int value = a.integer(1);
        const unsigned channel = static_cast<unsigned>(a.integer(2));
        const auto count = static_cast<int>(std::size(instruments));
        switch (cmd) {
        case 20: r.m_uint = midiOutGetNumDevs(); break;
        case 21: {
            MIDIOUTCAPSW caps{};
            if (value >= 0 && static_cast<UINT>(value) < midiOutGetNumDevs())
                midiOutGetDevCapsW(value, &caps, sizeof(caps));
            return_text(r, std::wstring_view(caps.szPname));
            break;
        }
        case 22:
            if (value < 0 || static_cast<UINT>(value) >= midiOutGetNumDevs()) break;
            close();
            r.m_bool = midiOutOpen(&device, value, 0, 0, CALLBACK_NULL) == 0;
            break;
        case 23: r.m_bool = device != nullptr; break;
        case 24: close(); r.m_bool = true; break;
        case 25:
            if (channel >= programs.size()) break;
            programs[channel] = value;
            if (value > 0 && value <= count) {
                short_message(0xC0, channel, value - 1, 0);
                r.m_bool = true;
            }
            break;
        case 26: r.m_int = static_cast<unsigned>(value) < programs.size() ? programs[value] : -1; break;
        case 27: r.m_int = count; break;
        case 28: return_text(r, value > 0 && value <= count ? instruments[value - 1] : ""); break;
        case 29: case 30: {
            if ((cmd == 29 && channel >= 16) || (cmd == 30 && (channel == 15 || channel > INT_MAX))) break;
            const auto note = a.has(1) ? a.data[1].m_byte : 0;
            short_message(cmd == 29 ? 0x90 : 0x80, channel & 0x0F, note, cmd == 29 ? 127 : 0);
            r.m_bool = true;
            break;
        }
        }
    }
};
}

template<> abi::pfn_interface_t EDK_WINAPI Type<0>::GetInterface(abi::InterfaceId id) { return unit_interface<Volume>(id); }
template<> abi::pfn_interface_t EDK_WINAPI Type<2>::GetInterface(abi::InterfaceId id) { return unit_interface<Midi>(id); }
}

extern "C" abi::pfn_interface_t EDK_WINAPI emmedia_GetInterface_SysVolume(abi::InterfaceId id) {
    return support_components::Type0::GetInterface(id);
}
extern "C" abi::pfn_interface_t EDK_WINAPI emmedia_GetInterface_MIDIPlay(abi::InterfaceId id) {
    return support_components::Type2::GetInterface(id);
}
