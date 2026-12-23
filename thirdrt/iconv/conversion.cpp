#include "library.hpp"

#include <cerrno>
#include <mutex>
#include <unordered_map>
#include <iconv.h>

namespace conversion {
namespace {
struct Converter {
    iconv_t cd;
    std::mutex mutex;

    Converter(const char* from, const char* to) : cd(iconv_open(to, from)) {}
    Converter(const Converter&) = delete;
    Converter& operator=(const Converter&) = delete;
    ~Converter() { if (valid()) iconv_close(cd); }
    bool valid() const { return cd != (iconv_t)-1; }
};

// The public ABI uses signed 32-bit IDs even on x64. Removing an ID does
// not destroy the converter while another caller is still using it.
std::mutex registry_mutex;
std::unordered_map<std::int32_t, std::shared_ptr<Converter>> registry;
std::int32_t last_id = 0;

Output run(iconv_t cd, edk::bytes_view bytes, Status ok) {
    // Never flush a persistent descriptor between calls, even on empty input.
    if (bytes.empty()) {
        if (ok) ok->set(true);
        return {};
    }

    constexpr std::size_t header = 2 * sizeof(std::int32_t);
    constexpr std::size_t limit = INT32_MAX - header;
    auto* in = reinterpret_cast<const char*>(bytes.data());
    std::size_t left = bytes.size();
    std::size_t capacity = (std::min)(left + 16, limit);
    std::size_t used = 0;
    Output result;
    result.bin.reset(static_cast<abi::byte_t*>(edk::host::alloc(header + capacity)));
    if (!result.bin) return {};

    for (;;) {
        auto* out = reinterpret_cast<char*>(result.bin.get() + header + used);
        std::size_t space = capacity - used;
        if (iconv(cd, &in, &left, &out, &space) != (std::size_t)-1) {
            if (ok) ok->set(true);
            used = capacity - space;
            if (!used) return {};
            const std::int32_t dims[]{1, static_cast<std::int32_t>(used)};
            std::memcpy(result.bin.get(), dims, header);
            return result;
        }
        if (errno != E2BIG || capacity == limit) return {};
        // Resume at libiconv's updated input and output positions.
        used = capacity - space;
        capacity = (std::min)(capacity * 2, limit);
        auto* grown = reinterpret_cast<abi::byte_t*>(edk::host::notify(
            abi::NotifySys::NrsMrealloc, reinterpret_cast<abi::notify_param_t>(result.bin.get()),
            static_cast<abi::notify_param_t>(header + capacity)));
        if (!grown) return {};
        result.bin.release();
        result.bin.reset(grown);
    }
}
} // namespace

Output convert(edk::bytes_view bytes, const char* from, const char* to, Status ok) {
    if (ok) ok->set(false);
    Converter converter(from, to);
    return converter.valid() ? run(converter.cd, bytes, ok) : Output{};
}

std::int32_t open(const char* from, const char* to) {
    auto converter = std::make_shared<Converter>(from, to);
    if (!converter->valid()) return -1;
    std::lock_guard lock(registry_mutex);
    if (last_id == INT32_MAX) return -1;
    registry.emplace(++last_id, std::move(converter));
    return last_id;
}

Output convert(std::int32_t id, edk::bytes_view bytes, Status ok) {
    if (ok) ok->set(false);
    std::shared_ptr<Converter> converter;
    {
        std::lock_guard lock(registry_mutex);
        auto it = registry.find(id);
        if (it == registry.end()) return {};
        converter = it->second;
    }
    std::lock_guard lock(converter->mutex);
    return run(converter->cd, bytes, ok);
}

bool close(std::int32_t id) {
    std::lock_guard lock(registry_mutex);
    return registry.erase(id) != 0;
}

void clear() {
    decltype(registry) previous;
    std::lock_guard lock(registry_mutex);
    previous.swap(registry);
}
} // namespace conversion
