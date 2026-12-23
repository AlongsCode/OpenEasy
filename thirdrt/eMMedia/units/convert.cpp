#include "component.hpp"
#include <mmreg.h>
#include <msacm.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

namespace support_components {
namespace {
using Microsoft::WRL::ComPtr;
constexpr DWORD max_audio_size = 0x3FFFFFFF;

struct ComSession {
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool usable() const { return SUCCEEDED(result) || result == RPC_E_CHANGED_MODE; }
    ~ComSession() { if (SUCCEEDED(result)) CoUninitialize(); }
};
struct MediaFoundation {
    HRESULT result = MFStartup(MF_VERSION, MFSTARTUP_LITE);
    ~MediaFoundation() { if (SUCCEEDED(result)) MFShutdown(); }
};
struct Driver {
    HACMDRIVER handle{};
    explicit Driver(HACMDRIVERID id) { acmDriverOpen(&handle, id, 0); }
    ~Driver() { if (handle) acmDriverClose(handle, 0); }
};
struct Stream {
    HACMSTREAM handle{};
    ~Stream() { if (handle) acmStreamClose(handle, 0); }
};

struct Format {
    std::vector<BYTE> bytes;
    explicit Format(const WAVEFORMATEX& f) : bytes(sizeof(f) + f.cbSize) {
        std::memcpy(bytes.data(), &f, bytes.size());
    }
    const WAVEFORMATEX& get() const { return *reinterpret_cast<const WAVEFORMATEX*>(bytes.data()); }
};
struct Encoder {
    std::wstring name;
    HACMDRIVERID id{};
    std::vector<Format> formats;
};
struct FormatSearch {
    HACMDRIVER driver;
    std::vector<Format>& formats;
};
BOOL CALLBACK collect_format(HACMDRIVERID, LPACMFORMATDETAILSW info, DWORD_PTR state, DWORD) {
    if (info->dwFormatTag == WAVE_FORMAT_PCM || info->cbwfx < sizeof(WAVEFORMATEX) ||
        sizeof(WAVEFORMATEX) + info->pwfx->cbSize > info->cbwfx) return TRUE;
    auto& search = *reinterpret_cast<FormatSearch*>(state);
    auto input = pcm_format(info->pwfx->nChannels, info->pwfx->nSamplesPerSec, 16);
    if (acmStreamOpen(nullptr, search.driver, &input, info->pwfx, nullptr, 0, 0,
                      ACM_STREAMOPENF_NONREALTIME | ACM_STREAMOPENF_QUERY)) return TRUE;
    try {
        search.formats.emplace_back(*info->pwfx);
    } catch (const std::bad_alloc&) {
        return FALSE;
    }
    return TRUE;
}
BOOL CALLBACK collect_encoder(HACMDRIVERID id, DWORD_PTR state, DWORD) {
    ACMDRIVERDETAILSW details{};
    details.cbStruct = sizeof(details);
    if (acmDriverDetailsW(id, &details, 0)) return TRUE;
    Driver driver(id);
    if (!driver.handle) return TRUE;
    DWORD bytes{};
    if (acmMetrics(reinterpret_cast<HACMOBJ>(driver.handle), ACM_METRIC_MAX_SIZE_FORMAT, &bytes) ||
        bytes < sizeof(WAVEFORMATEX)) return TRUE;
    auto& encoders = *reinterpret_cast<std::vector<Encoder>*>(state);
    try {
        Encoder encoder{details.szShortName, id, {}};
        std::vector<BYTE> format(bytes);
        ACMFORMATDETAILSW info{};
        info.cbStruct = sizeof(info);
        info.pwfx = reinterpret_cast<WAVEFORMATEX*>(format.data());
        info.cbwfx = bytes;
        FormatSearch search{driver.handle, encoder.formats};
        if (!acmFormatEnumW(driver.handle, &info, collect_format,
            reinterpret_cast<DWORD_PTR>(&search), 0) && !encoder.formats.empty())
            encoders.push_back(std::move(encoder));
    } catch (const std::bad_alloc&) {
        return FALSE;
    }
    return TRUE;
}

struct PcmAudio {
    std::vector<BYTE> bytes;
    UINT32 rate{}, channels{};
};

bool decode(std::wstring_view filename, PcmAudio& pcm) {
    if (filename.empty()) return false;
    ComSession com;
    if (!com.usable()) return false;
    MediaFoundation mf;
    if (FAILED(mf.result)) return false;
    ComPtr<IMFSourceReader> reader;
    const std::wstring file(filename);
    if (FAILED(MFCreateSourceReaderFromURL(file.c_str(), nullptr, &reader))) return false;
    constexpr DWORD audio = MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    if (FAILED(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE)) ||
        FAILED(reader->SetStreamSelection(audio, TRUE))) return false;
    ComPtr<IMFMediaType> request, actual;
    if (FAILED(MFCreateMediaType(&request)) || FAILED(request->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) ||
        FAILED(request->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) ||
        FAILED(request->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) ||
        FAILED(reader->SetCurrentMediaType(audio, nullptr, request.Get())) ||
        FAILED(reader->GetCurrentMediaType(audio, &actual))) return false;
    UINT32 bits{};
    if (FAILED(actual->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits)) || bits != 16 ||
        FAILED(actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &pcm.rate)) || !pcm.rate ||
        FAILED(actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &pcm.channels)) || !pcm.channels || pcm.channels > 32)
        return false;
    for (;;) {
        DWORD flags{};
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(audio, 0, nullptr, &flags, nullptr, &sample)) ||
            (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED))) return false;
        if (sample) {
            ComPtr<IMFMediaBuffer> contiguous;
            BYTE* data{};
            DWORD length{};
            if (FAILED(sample->ConvertToContiguousBuffer(&contiguous)) ||
                FAILED(contiguous->Lock(&data, nullptr, &length))) return false;
            const bool ok = length <= max_audio_size - pcm.bytes.size();
            try {
                if (ok && length) pcm.bytes.insert(pcm.bytes.end(), data, data + length);
            } catch (...) {
                contiguous->Unlock();
                throw;
            }
            contiguous->Unlock();
            if (!ok) return false;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) return !pcm.bytes.empty();
    }
}

bool resample(const PcmAudio& in, const WAVEFORMATEX& target, std::vector<BYTE>& output) {
    const auto frames = in.bytes.size() / (in.channels * 2ull);
    const DWORD rate = target.nSamplesPerSec;
    const WORD channels = target.nChannels, bits = target.wBitsPerSample;
    if (!frames || !rate || !channels || (bits != 8 && bits != 16)) return false;
    const auto count = frames * rate / in.rate;
    if (!count || count > max_audio_size / target.nBlockAlign) return false;
    output.resize(static_cast<std::size_t>(count * target.nBlockAlign));
    const auto sample = [&](std::size_t frame, UINT32 channel) {
        std::int16_t value{};
        std::memcpy(&value, in.bytes.data() + (frame * in.channels + channel) * 2, 2);
        return static_cast<int>(value);
    };
    const auto channel_sample = [&](std::size_t frame, WORD channel) {
        if (channels != 1 || in.channels <= 1) return sample(frame, std::min<UINT32>(channel, in.channels - 1));
        int total{};
        for (UINT32 i = 0; i < in.channels; ++i) total += sample(frame, i);
        return total / static_cast<int>(in.channels);
    };
    for (std::size_t i = 0; i < count; ++i) {
        const auto tick = static_cast<std::uint64_t>(i) * in.rate;
        const auto before = static_cast<std::size_t>(tick / rate);
        const auto after = static_cast<std::size_t>(std::min<std::uint64_t>(before + 1, frames - 1));
        const auto fraction = static_cast<std::int64_t>(tick % rate);
        for (WORD channel = 0; channel < channels; ++channel) {
            const auto left = channel_sample(before, channel);
            const auto right = channel_sample(after, channel);
            const auto value = static_cast<short>(left + (right - left) * fraction / rate);
            auto* dst = output.data() + i * target.nBlockAlign + channel * (bits / 8);
            if (bits == 16) std::memcpy(dst, &value, 2);
            else *dst = static_cast<BYTE>((value + 32768) / 256);
        }
    }
    return true;
}

bool compress(const Encoder& encoder, WAVEFORMATEX& pcm, const WAVEFORMATEX& out,
              std::vector<BYTE>& input, std::vector<BYTE>& output) {
    Driver driver(encoder.id);
    Stream stream;
    if (!driver.handle || acmStreamOpen(&stream.handle, driver.handle, &pcm,
        const_cast<WAVEFORMATEX*>(&out), nullptr, 0, 0, ACM_STREAMOPENF_NONREALTIME)) return false;
    DWORD size{};
    if (acmStreamSize(stream.handle, static_cast<DWORD>(input.size()), &size, ACM_STREAMSIZEF_SOURCE) ||
        !size || size > max_audio_size) return false;
    // ACM allocates whole output blocks. Pad the last input block and use
    // the RIFF fact chunk to preserve the actual number of audio frames.
    DWORD alignedInput{};
    if (acmStreamSize(stream.handle, size, &alignedInput, ACM_STREAMSIZEF_DESTINATION) ||
        alignedInput > max_audio_size) return false;
    const auto originalSize = input.size();
    if (alignedInput > originalSize) input.resize(alignedInput);
    output.resize(size);
    ACMSTREAMHEADER header{};
    header.cbStruct = sizeof(header);
    header.pbSrc = input.data();
    header.cbSrcLength = static_cast<DWORD>(input.size());
    header.pbDst = output.data();
    header.cbDstLength = size;
    if (acmStreamPrepareHeader(stream.handle, &header, 0)) return false;
    const auto result = acmStreamConvert(stream.handle, &header,
        ACM_STREAMCONVERTF_START | ACM_STREAMCONVERTF_END | ACM_STREAMCONVERTF_BLOCKALIGN);
    acmStreamUnprepareHeader(stream.handle, &header, 0);
    output.resize(header.cbDstLengthUsed);
    return result == 0 && header.cbSrcLengthUsed >= originalSize && !output.empty();
}

struct AudioConvert final : Component {
    AudioConvert() : Component(L"音频转换") {}
    std::vector<Encoder> encoders;
    int current{-1};

    bool initialize() {
        if (!encoders.empty()) return true;
        std::vector<Encoder> next;
        acmDriverEnum(collect_encoder, reinterpret_cast<DWORD_PTR>(&next), 0);
        for (int i = 0; i < static_cast<int>(next.size()); ++i) {
            auto& encoder = next[i];
            const bool mp3 = std::ranges::any_of(encoder.formats, [](const auto& f) {
                return f.get().wFormatTag == WAVE_FORMAT_MPEGLAYER3;
            });
            if (mp3) {
                encoder.name = L"MPEG Layer-3";
                if (current < 0) current = i;
            }
        }
        Encoder pcm{L"PCM", nullptr, {}};
        for (int rate : {8000, 11025, 22050, 44100, 48000})
            for (int channels : {1, 2})
                for (int bits : {8, 16})
                    pcm.formats.emplace_back(pcm_format(channels, rate, bits));
        if (current < 0) current = static_cast<int>(next.size());
        next.push_back(std::move(pcm));
        encoders = std::move(next);
        return true;
    }
    int find(std::wstring_view name) const {
        for (int i = 0; i < static_cast<int>(encoders.size()); ++i) {
            const auto& item = encoders[i].name;
            if (CompareStringOrdinal(item.c_str(), static_cast<int>(item.size()), name.data(),
                                     static_cast<int>(name.size()), TRUE) == CSTR_EQUAL) return i;
        }
        return -1;
    }
    bool transcode(std::wstring_view source, std::wstring_view destination, const Format& format) {
        PcmAudio audio;
        if (!decode(source, audio)) return false;
        const auto& desired = format.get();
        auto input_format = pcm_format(desired.nChannels, desired.nSamplesPerSec,
                                       desired.wFormatTag == WAVE_FORMAT_PCM ? desired.wBitsPerSample : 16);
        std::vector<BYTE> input, output;
        if (!resample(audio, input_format, input)) return false;
        if (!encoders[current].id) return write_wave(destination, desired, input, true);
        const auto frames = static_cast<DWORD>(input.size() / input_format.nBlockAlign);
        return compress(encoders[current], input_format, desired, input, output) &&
            write_wave(destination, desired, output, true, frames);
    }
    void run(int cmd, Result& r, const Arg& a) override {
        if (cmd == 77) {
            return_text(r, current < 0 ? std::wstring_view{} : encoders[current].name);
            return;
        }
        if (!initialize()) return;
        const int idx = a.integer(1);
        const auto& selected = encoders[current];
        switch (cmd) {
        case 71: r.m_bool = true; break;
        case 72: r.m_int = static_cast<int>(selected.formats.size()); break;
        case 73:
            if (idx >= 0 && static_cast<std::size_t>(idx) < selected.formats.size() &&
                a.has(2) && a.data[2].m_pBool && a.has(3) && a.data[3].m_pInt && a.has(4) && a.data[4].m_pInt) {
                const auto& f = selected.formats[idx].get();
                *a.data[2].m_pBool = f.nChannels < 2;
                a.output(3, static_cast<int>(f.nSamplesPerSec / 1000));
                a.output(4, static_cast<int>(f.nAvgBytesPerSec * 8 / 1000));
                r.m_bool = true;
            }
            break;
        case 74: {
            const int index = a.integer(3);
            if (index >= 0 && static_cast<std::size_t>(index) < selected.formats.size())
                r.m_bool = transcode(edk::os::to_wide(a.text(1)), edk::os::to_wide(a.text(2)), selected.formats[index]);
            break;
        }
        case 75: r.m_int = static_cast<int>(encoders.size()); break;
        case 76:
            return_text(r, idx >= 0 && static_cast<std::size_t>(idx) < encoders.size()
                ? std::wstring_view(encoders[idx].name) : std::wstring_view{});
            break;
        case 78: {
            const auto id = find(edk::os::to_wide(a.text(1)));
            if (id >= 0) {
                current = id;
                r.m_bool = true;
            }
            break;
        }
        }
    }
};
}

template<> abi::pfn_interface_t EDK_WINAPI Type<7>::GetInterface(abi::InterfaceId id) {
    return unit_interface<AudioConvert>(id);
}
}

extern "C" abi::pfn_interface_t EDK_WINAPI emmedia_GetInterface_AudioConvert(abi::InterfaceId id) {
    return support_components::Type7::GetInterface(id);
}


