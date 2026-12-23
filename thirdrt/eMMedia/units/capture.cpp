#include "component.hpp"
#include <mutex>
#include <thread>

namespace support_components {
namespace {
class Capture {
public:
    explicit Capture(bool waveform) : waveform(waveform) {}
    ~Capture() { close(); }

    bool start(const WAVEFORMATEX& format, UINT device, DWORD block = 4096) {
        if (!close()) return false;
        auto new_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!new_event) return false;
        if (waveInOpen(&input, device, &format, reinterpret_cast<DWORD_PTR>(new_event), 0, CALLBACK_EVENT)) {
            CloseHandle(new_event);
            return false;
        }
        event = new_event;
        data.clear();
        latest.fill(0);
        recorded_format = format;
        failed = false;
        cursor = 0;
        for (auto& slot : slots) {
            slot.header = {};
            slot.queued = false;
            slot.header.lpData = reinterpret_cast<char*>(slot.buffer.data());
            slot.header.dwBufferLength = block;
            if (waveInPrepareHeader(input, &slot.header, sizeof(WAVEHDR)) || !queue(slot)) {
                close();
                return false;
            }
        }
        requeue = true;
        if (waveInStart(input)) {
            close();
            return false;
        }
        try {
            worker = std::jthread([this](std::stop_token stop) {
                while (!stop.stop_requested()) {
                    WaitForSingleObject(event, INFINITE);
                    std::lock_guard lock(mutex);
                    if (stop.stop_requested()) break;
                    drain();
                }
            });
        } catch (const std::system_error&) {
            close();
            return false;
        }
        return true;
    }
    bool open() const { return input != nullptr; }
    bool recording() {
        std::lock_guard lock(mutex);
        return input && requeue && !failed;
    }
    bool pause() { return !input || waveInStop(input) == 0; }
    bool resume() { return !input || waveInStart(input) == 0; }
    bool stop() {
        std::lock_guard lock(mutex);
        if (!input) return true;
        requeue = false;
        if (waveInReset(input)) return false;
        // Reset returns the queued headers. The worker may still be waking up.
        drain();
        return true;
    }
    bool close() {
        if (!input) return true;
        const bool stopped = stop();
        if (worker.joinable()) {
            worker.request_stop();
            SetEvent(event);
            worker.join();
        }
        if (!stopped) return false;
        for (auto& slot : slots) {
            if ((slot.header.dwFlags & WHDR_PREPARED) &&
                waveInUnprepareHeader(input, &slot.header, sizeof(WAVEHDR))) return false;
        }
        if (waveInClose(input)) return false;
        input = nullptr;
        CloseHandle(std::exchange(event, nullptr));
        return true;
    }
    int position() const {
        MMTIME time{};
        time.wType = TIME_BYTES;
        return input && !waveInGetPosition(input, &time, sizeof(time)) ? static_cast<int>(time.u.cb) : -1;
    }
    short sample(int index) {
        std::lock_guard lock(mutex);
        return latest[index];
    }
    bool save(std::wstring_view path, const WAVEFORMATEX& fallback, bool overwrite) {
        if (!overwrite && GetFileAttributesW(std::wstring(path).c_str()) != INVALID_FILE_ATTRIBUTES)
            return false;
        if (!close() || failed) return false;
        return write_wave(path, recorded_format.nChannels ? recorded_format : fallback, data, overwrite);
    }
private:
    struct Slot {
        WAVEHDR header{};
        std::array<BYTE, 4096> buffer{};
        bool queued{};
    };
    bool queue(Slot& slot) {
        slot.queued = waveInAddBuffer(input, &slot.header, sizeof(WAVEHDR)) == 0;
        return slot.queued;
    }
    void drain() {
        for (std::size_t i = 0; i < slots.size(); ++i) {
            auto& slot = slots[cursor];
            if (!slot.queued || !(slot.header.dwFlags & WHDR_DONE)) break;
            slot.queued = false;
            harvest(slot);
            cursor = (cursor + 1) % slots.size();
        }
    }
    void harvest(Slot& slot) {
        auto& header = slot.header;
        const auto count = std::min<std::size_t>(header.dwBytesRecorded, slot.buffer.size());
        if (waveform) {
            if (count) std::memcpy(latest.data(), slot.buffer.data(), count);
        } else if (!failed && count) {
            try {
                if (data.size() > 0xFFFFFFFFull - 131072 - count) failed = true;
                else data.insert(data.end(), slot.buffer.begin(), slot.buffer.begin() + count);
            } catch (const std::bad_alloc&) {
                failed = true;
            }
        }
        header.dwBytesRecorded = 0;
        if (requeue && !failed && !queue(slot)) failed = true;
    }

    const bool waveform;
    HWAVEIN input{};
    HANDLE event{};
    std::mutex mutex;
    std::jthread worker;
    bool requeue{}, failed{};
    WAVEFORMATEX recorded_format{};
    std::array<Slot, 4> slots{};
    std::size_t cursor{};
    std::array<short, 2048> latest{};
    std::vector<BYTE> data;
};

struct Recording final : Component {
    Recording() : Component(L"录音") {}
    Capture capture{false};
    WAVEFORMATEX format = pcm_format(1, 8000, 16);

    bool set_format(int channels, int rate, int bits) {
        if ((channels != 1 && channels != 2) || (bits != 8 && bits != 16) ||
            (rate != 8000 && rate != 11025 && rate != 22050 && rate != 44100)) return false;
        format = pcm_format(channels, rate, bits);
        return true;
    }
    void run(int cmd, Result& r, const Arg& a) override {
        switch (cmd) {
        case 11: r.m_bool = capture.start(format, WAVE_MAPPER); break;
        case 12: r.m_bool = capture.recording(); break;
        case 13: r.m_bool = capture.pause(); break;
        case 14: r.m_bool = capture.resume(); break;
        case 15: r.m_bool = capture.stop(); break;
        case 16: r.m_bool = set_format(a.integer(1, 1), a.integer(2, 8000), a.integer(3, 16)); break;
        case 17:
            a.output(1, format.nChannels);
            a.output(2, static_cast<int>(format.nSamplesPerSec));
            a.output(3, format.wBitsPerSample);
            r.m_bool = true;
            break;
        case 18: r.m_bool = capture.save(edk::os::to_wide(a.text(1)), format, a.integer(2, 1) != 0); break;
        case 19: r.m_int = capture.position(); break;
        }
    }
};

struct Waveform final : Component {
    Waveform() : Component(L"录音音波") {}
    Capture capture{true};
    int interval{400};

    void run(int cmd, Result& r, const Arg& a) override {
        switch (cmd) {
        case 31: r.m_bool = capture.start(pcm_format(1, 11025, 16), 0); break;
        case 32: r.m_bool = capture.open(); break;
        case 33: capture.close(); r.m_bool = true; break;
        case 34:
            if (a.integer(1) >= 0) {
                interval = a.integer(1);
                SetTimer(window, 100, static_cast<UINT>(interval), nullptr);
                r.m_bool = true;
            }
            break;
        case 35: r.m_int = interval; break;
        case 36: r.m_int = 2048; break;
        case 37: {
            const int n = a.integer(2);
            if (n < 1 || n > 2048 || !a.has(1) || !a.data[1].m_pShort) break;
            *a.data[1].m_pShort = capture.sample(n - 1);
            r.m_bool = true;
            break;
        }
        }
    }
};
}

template<> abi::pfn_interface_t EDK_WINAPI Type<1>::GetInterface(abi::InterfaceId id) { return unit_interface<Recording>(id); }
template<> abi::pfn_interface_t EDK_WINAPI Type<3>::GetInterface(abi::InterfaceId id) { return unit_interface<Waveform>(id); }
}

extern "C" abi::pfn_interface_t EDK_WINAPI emmedia_GetInterface_WaveRecord(abi::InterfaceId id) {
    return support_components::Type1::GetInterface(id);
}
extern "C" abi::pfn_interface_t EDK_WINAPI emmedia_GetInterface_WaveInForm(abi::InterfaceId id) {
    return support_components::Type3::GetInterface(id);
}

