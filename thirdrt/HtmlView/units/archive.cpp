#include "archive.hpp"

#include <string_view>
#include <utility>

namespace htmlview {
namespace {

constexpr std::uint32_t archive_version = 1;

} // namespace

void load_properties(edk::archive_reader& archive, SavedProperties& properties) {
    auto next = archive;
    std::uint32_t version{};
    next >> version;
    if (version > archive_version)
        throw edk::archive_error("超文本浏览框的属性存档版本过高");

    SavedProperties loaded;
    std::int32_t length{};
    next >> loaded.font_size >> loaded.offline >> loaded.silent >> length;
    if (length > 0) {
        const auto bytes = next.read_raw(static_cast<std::size_t>(length));
        const std::string_view url(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        loaded.url = url.substr(0, url.find('\0'));
    }

    properties = std::move(loaded);
    archive = next;
}

void save_properties(edk::archive_writer& archive, const SavedProperties& properties) {
    const auto url = std::string_view(properties.url);
    const auto text = url.substr(0, url.find('\0'));
    // 原库的 SerializeCString 写入四字节长度和地址原始字节。
    archive << archive_version << properties.font_size << properties.offline << properties.silent
            << edk::bytes_view{reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

} // namespace htmlview
