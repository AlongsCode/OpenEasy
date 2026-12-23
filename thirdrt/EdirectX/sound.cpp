#include "runtime.hpp"
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <initguid.h>
#include <dsound.h>
#include <wrl/client.h>
#include <atomic>
#pragma comment(lib, "winmm.lib")
namespace dx {
namespace {
using namespace std;
using Microsoft::WRL::ComPtr;
struct Track : Object {
    inline static atomic<unsigned> next{};
    wstring alias = L"edx" + to_wstring(++next);
    bool opened{};
    HWND window{};
    int track = 1;
    array<int, 100> lengths{};
    bool mci(wstring action, wstring extra = L"") {
        return opened && !mciSendStringW((action + L" " + alias + L" " + extra).c_str(), nullptr, 0, window);
    }
    int query(wstring field) {
        wchar_t s[128]{};
        if (!opened || mciSendStringW((L"status " + alias + L" " + field).c_str(), s, 128, nullptr))
            return 0;
        return _wtoi(s);
    }
    bool open(wstring path) {
        mci(L"close");
        opened = !mciSendStringW((L"open " + path + L" alias " + alias).c_str(), nullptr, 0, window);
        return opened;
    }
    ~Track() { mci(L"close"); }
};
struct Mixer : Object {
    ComPtr<IDirectSound8> device;
    ComPtr<IDirectSoundBuffer> primary;
    ComPtr<IDirectSound3DListener> listener;
    bool enabled = true, continuous = true;
    HWND window{};
    bool start(HWND h, bool exclusive) {
        if (!IsWindow(h))
            return false;
        static auto create = [] {
            auto lib = LoadLibraryExW(L"dsound.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            return lib ? (decltype(&DirectSoundCreate8))GetProcAddress(lib, "DirectSoundCreate8") : nullptr;
        }();
        ComPtr<IDirectSound8> d;
        if (!create || FAILED(create(nullptr, &d, nullptr)) ||
            FAILED(d->SetCooperativeLevel(h, exclusive ? DSSCL_EXCLUSIVE : DSSCL_PRIORITY)))
            return false;
        window = h;
        device = d;
        primary.Reset();
        listener.Reset();
        return true;
    }
    bool setup(bool spatial) {
        if (!device)
            return false;
        if (primary && (!spatial || listener))
            return true;
        primary.Reset();
        DSBUFFERDESC desc{};
        desc.dwSize = sizeof desc;
        desc.dwFlags = DSBCAPS_PRIMARYBUFFER | (spatial ? DSBCAPS_CTRL3D : 0);
        if (FAILED(device->CreateSoundBuffer(&desc, &primary, nullptr)))
            return false;
        if (spatial &&
            FAILED(primary->QueryInterface(IID_IDirectSound3DListener, (void **)listener.GetAddressOf())))
            return false;
        return true;
    }
};
struct Wave : Object {
    shared_ptr<Mixer> mixer;
    vector<ComPtr<IDirectSoundBuffer>> pool;
    ComPtr<IDirectSound3DBuffer> spatial;
    int index = 0;
    bool use3d = false;
    bool load(shared_ptr<Mixer> owner, wstring path, int count) {
        if (!owner || !owner->device || path.empty())
            return false;
        HMMIO file = mmioOpenW(path.data(), nullptr, MMIO_READ | MMIO_ALLOCBUF);
        if (!file)
            return false;
        struct Close {
            HMMIO handle;
            ~Close() { mmioClose(handle, 0); }
        } close{file};
        MMCKINFO riff{}, fmt{}, data{};
        riff.fccType = mmioFOURCC('W', 'A', 'V', 'E');
        fmt.ckid = mmioFOURCC('f', 'm', 't', ' ');
        data.ckid = mmioFOURCC('d', 'a', 't', 'a');
        if (mmioDescend(file, &riff, nullptr, MMIO_FINDRIFF) || mmioDescend(file, &fmt, &riff, MMIO_FINDCHUNK) ||
            fmt.cksize < 16 || fmt.cksize > 65536)
            return false;
        vector<BYTE> bytes(fmt.cksize + sizeof(WAVEFORMATEX));
        if (mmioRead(file, (char *)bytes.data(), fmt.cksize) != fmt.cksize || mmioAscend(file, &fmt, 0) ||
            mmioDescend(file, &data, &riff, MMIO_FINDCHUNK) || !data.cksize || data.cksize > DSBSIZE_MAX)
            return false;
        auto format = (WAVEFORMATEX *)bytes.data();
        if (format->wFormatTag == WAVE_FORMAT_PCM)
            format->cbSize = 0;
        else if (sizeof(WAVEFORMATEX) + format->cbSize > fmt.cksize)
            return false;
        DSBUFFERDESC desc{};
        desc.dwSize = sizeof desc;
        desc.dwFlags = DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLFREQUENCY | DSBCAPS_GETCURRENTPOSITION2 |
                       (use3d ? DSBCAPS_CTRL3D : DSBCAPS_CTRLPAN) | (owner->continuous ? DSBCAPS_GLOBALFOCUS : 0);
        desc.dwBufferBytes = data.cksize;
        desc.lpwfxFormat = format;
        ComPtr<IDirectSoundBuffer> first;
        if (FAILED(owner->device->CreateSoundBuffer(&desc, &first, nullptr)))
            return false;
        void *p{};
        DWORD len{};
        if (FAILED(first->Lock(0, data.cksize, &p, &len, nullptr, nullptr, 0)))
            return false;
        auto read = mmioRead(file, (char *)p, len);
        first->Unlock(p, len, nullptr, 0);
        if (read != data.cksize)
            return false;
        vector<ComPtr<IDirectSoundBuffer>> list{first};
        for (int i = 1; i < min(count, 32); ++i) {
            ComPtr<IDirectSoundBuffer> copy;
            if (FAILED(owner->device->DuplicateSoundBuffer(first.Get(), &copy)))
                return false;
            list.push_back(copy);
        }
        spatial.Reset();
        if (use3d)
            first->QueryInterface(IID_IDirectSound3DBuffer, (void **)spatial.GetAddressOf());
        pool = move(list);
        index = 0;
        mixer = move(owner);
        return true;
    }
    bool play(int id, Args a) {
        if (!mixer || !mixer->enabled || pool.empty())
            return false;
        for (size_t i = 0; i < pool.size(); ++i) {
            DWORD state{};
            pool[index]->GetStatus(&state);
            if (!(state & DSBSTATUS_PLAYING))
                break;
            index = (index + 1) % int(pool.size());
        }
        auto *b = pool[index].Get();
        if (id == 232) {
            if (FAILED(b->SetPan(a.n(1))) || FAILED(b->SetVolume(a.n(2))) || FAILED(b->SetFrequency(a.n(3))))
                return false;
        } else if (id == 233) {
            if (!spatial ||
                FAILED(spatial->SetPosition(float(a.n(1)), float(a.n(2)), float(a.n(3)), DS3D_IMMEDIATE)))
                return false;
        }
        return SUCCEEDED(b->SetCurrentPosition(0)) &&
               SUCCEEDED(b->Play(0, 0, a.n(id == 231 ? 1 : 4) ? DSBPLAY_LOOPING : 0));
    }
};
bool control(int id, V &o, Args a, Mixer &m) {
    int x = a.n(1), y = a.n(2);
    switch (id) {
    case 213:
        return m.start(a.hwnd(1), y);
    case 214:
        return m.setup(true);
    case 215: {
        DSCAPS c{};
        c.dwSize = sizeof c;
        return m.device && SUCCEEDED(m.device->GetCaps(&c));
    }
    case 216: {
        if (!m.setup(false) || x <= 0)
            return false;
        WAVEFORMATEX f{};
        f.wFormatTag = WAVE_FORMAT_PCM;
        f.wBitsPerSample = y ? 16 : 8;
        f.nChannels = a.n(3) ? 2 : 1;
        f.nSamplesPerSec = x;
        f.nBlockAlign = f.nChannels * f.wBitsPerSample / 8;
        f.nAvgBytesPerSec = x * f.nBlockAlign;
        return SUCCEEDED(m.primary->SetFormat(&f));
    }
    case 217:
        m.continuous = a.n(1, 1);
        return true;
    case 218:
        return m.listener && SUCCEEDED(m.listener->SetDopplerFactor(a.f(1), 0)) &&
               SUCCEEDED(m.listener->SetRolloffFactor(a.f(2), 0)) &&
               SUCCEEDED(m.listener->SetDistanceFactor(a.f(3), 0));
    case 219:
        return m.listener && SUCCEEDED(m.listener->SetPosition(a.f(1), a.f(2), a.f(3), 0)) &&
               (!a.n(10) ||
                SUCCEEDED(m.listener->SetOrientation(a.f(4), a.f(5), a.f(6), a.f(7), a.f(8), a.f(9), 0)));
    case 220:
        m.enabled = x;
        break;
    case 221:
        return m.enabled;
    case 222:
    case 223: {
        if (unsigned(x) > 100 || unsigned(y) > 100)
            return false;
        auto value = MAKELONG(y * 65535 / 100, x * 65535 / 100);
        return (id == 222 ? midiOutSetVolume((HMIDIOUT)UINT_PTR(MIDI_MAPPER), value)
                          : waveOutSetVolume((HWAVEOUT)UINT_PTR(WAVE_MAPPER), value)) == MMSYSERR_NOERROR;
    }
    case 225:
    case 226: {
        DWORD value{};
        auto err = id == 225 ? midiOutGetVolume((HMIDIOUT)UINT_PTR(MIDI_MAPPER), &value)
                             : waveOutGetVolume((HWAVEOUT)UINT_PTR(WAVE_MAPPER), &value);
        o.m_int = err ? -1 : MulDiv(x ? HIWORD(value) : LOWORD(value), 100, 65535);
        break;
    }
    case 224:
    case 227: {
        MIXERLINEW line{};
        line.cbStruct = sizeof line;
        line.dwComponentType = MIXERLINE_COMPONENTTYPE_SRC_COMPACTDISC;
        if (mixerGetLineInfoW(nullptr, &line, MIXER_GETLINEINFOF_COMPONENTTYPE))
            return false;
        MIXERCONTROLW c{};
        MIXERLINECONTROLSW lc{};
        lc.cbStruct = sizeof lc;
        lc.dwLineID = line.dwLineID;
        lc.dwControlType = MIXERCONTROL_CONTROLTYPE_VOLUME;
        lc.cControls = 1;
        lc.cbmxctrl = sizeof c;
        lc.pamxctrl = &c;
        if (mixerGetLineControlsW(nullptr, &lc, MIXER_GETLINECONTROLSF_ONEBYTYPE))
            return false;
        MIXERCONTROLDETAILS_UNSIGNED values[2]{};
        MIXERCONTROLDETAILS d{};
        d.cbStruct = sizeof d;
        d.dwControlID = c.dwControlID;
        d.cChannels = (c.fdwControl & MIXERCONTROL_CONTROLF_UNIFORM) ? 1 : line.cChannels;
        if (!d.cChannels || d.cChannels > 2)
            return false;
        d.cbDetails = sizeof values[0];
        d.paDetails = values;
        if (id == 224) {
            if (unsigned(x) > 100 || unsigned(y) > 100)
                return false;
            values[0].dwValue = MulDiv(y, c.Bounds.dwMaximum, 100);
            values[1].dwValue = MulDiv(x, c.Bounds.dwMaximum, 100);
            return mixerSetControlDetails(nullptr, &d, MIXER_SETCONTROLDETAILSF_VALUE) == 0;
        }
        if (!mixerGetControlDetailsW(nullptr, &d, MIXER_GETCONTROLDETAILSF_VALUE))
            o.m_int = MulDiv(values[x && d.cChannels == 2].dwValue, 100, c.Bounds.dwMaximum);
        break;
    }
    }
    return false;
}
} // namespace
Ref audio(int id) {
    if (id == 211)
        return make_shared<Mixer>();
    if (id == 228)
        return make_shared<Wave>();
    return make_shared<Track>();
}
void sound(int id, V &o, Args a) {
    int x = a.n(1), y = a.n(2);
    if (id < 211) {
        auto p = object<Track>(a);
        if (!p)
            return;
        switch (id) {
        case 195:
            p->window = a.hwnd(1);
            break;
        case 196: {
            auto name = a.str(1);
            if (name.empty() || name.find(L'"') != wstring::npos)
                return;
            o.m_bool = p->open(L"\"" + name + L"\" type sequencer") && p->mci(L"play");
            break;
        }
        case 197:
        case 209:
            o.m_bool = p->mci(L"stop");
            break;
        case 198:
            o.m_bool = p->mci(L"pause");
            break;
        case 199:
            o.m_bool = p->mci(L"resume");
            break;
        case 200:
            o.m_bool = p->mci(L"play", L"from 0");
            break;
        case 203:
            o.m_int = p->query(L"number of tracks");
            break;
        case 204:
            p->track = x;
            break;
        case 205:
            o.m_int = p->query(L"length");
            break;
        case 206:
            if (unsigned(x) < 100)
                p->lengths[x] = y;
            break;
        case 207:
            if (unsigned(x) < 100)
                o.m_int = p->lengths[x];
            break;
        case 208:
            p->mci(L"set", L"time format tmsf");
            p->mci(L"play", L"from " + to_wstring(x ? x : p->track));
            break;
        case 210:
            if (p->open(L"cdaudio")) {
                p->mci(L"set", L"time format milliseconds");
                o.m_int = p->query(L"number of tracks");
                for (int i = 1; i <= min(99, o.m_int); ++i)
                    p->lengths[i] = p->query(L"length track " + to_wstring(i));
            }
            break;
        }
        return;
    }
    if (id <= 227) {
        if (auto m = object<Mixer>(a))
            if (control(id, o, a, *m))
                o.m_bool = 1;
        return;
    }
    auto w = object<Wave>(a);
    if (!w)
        return;
    if (id == 230) {
        o.m_bool = w->load(object<Mixer>(a, 1), a.str(2), a.n(3, 1));
        return;
    }
    if (id == 244) {
        w->use3d = true;
        o.m_bool = w->pool.empty() || w->spatial;
        return;
    }
    if (w->pool.empty())
        return;
    auto b = w->pool[w->index];
    LONG n{};
    DWORD d{};
    switch (id) {
    case 231:
    case 232:
    case 233:
        o.m_bool = w->play(id, a);
        break;
    case 234:
        o.m_bool = 1;
        for (auto &item : w->pool)
            if (FAILED(item->Stop()))
                o.m_bool = 0;
        break;
    case 235:
        for (auto &item : w->pool)
            item->SetVolume(x);
        break;
    case 236:
        b->GetVolume(&n);
        o.m_int = n;
        break;
    case 237:
        for (auto &item : w->pool)
            item->SetPan(x);
        break;
    case 238:
        b->GetPan(&n);
        o.m_int = n;
        break;
    case 239:
        for (auto &item : w->pool)
            item->SetFrequency(x);
        break;
    case 240:
        b->GetFrequency(&d);
        o.m_int = d;
        break;
    case 241:
        for (auto &item : w->pool)
            if (SUCCEEDED(item->GetStatus(&d)) && (d & DSBSTATUS_PLAYING))
                o.m_bool = 1;
        break;
    case 242:
        o.m_bool = w->spatial && SUCCEEDED(w->spatial->SetConeOrientation(a.f(1), a.f(2), a.f(3), 0)) &&
                   SUCCEEDED(w->spatial->SetConeAngles(a.n(4), a.n(5), 0)) &&
                   SUCCEEDED(w->spatial->SetConeOutsideVolume(a.n(6), 0));
        break;
    case 243:
        o.m_bool = w->spatial && SUCCEEDED(w->spatial->SetMode(x, 0)) &&
                   SUCCEEDED(w->spatial->SetMinDistance(a.f(2), 0)) &&
                   SUCCEEDED(w->spatial->SetMaxDistance(a.f(3), 0)) &&
                   SUCCEEDED(w->spatial->SetVelocity(a.f(4), a.f(5), a.f(6), 0));
        break;
    }
}
} // namespace dx
