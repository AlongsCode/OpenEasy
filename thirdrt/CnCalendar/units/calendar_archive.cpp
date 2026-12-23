#include "calendar_archive.hpp"

#include <string_view>
#include <utility>

namespace cncalendar {
namespace {

constexpr std::int32_t date_archive_version = 3;
constexpr std::int32_t month_archive_version = 2;

constexpr std::int32_t archive_version(ControlKind kind) {
    return kind == ControlKind::Date ? date_archive_version : month_archive_version;
}

std::string read_format(edk::archive_reader& archive) {
    std::int32_t length{};
    archive >> length;
    if (length < 0) throw edk::archive_error("农历控件的格式化文本长度无效");
    if (length == 0) return {};
    const auto data = archive.read_raw(static_cast<std::size_t>(length));
    const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
    return std::string(text.substr(0, text.find('\0')));
}

} // namespace

void load_properties(edk::archive_reader& archive, ControlKind kind, SavedProperties& properties) {
    auto next = archive;
    std::int32_t version{};
    next >> version;
    if (version < 0 || version > archive_version(kind))
        throw edk::archive_error("农历控件的属性存档版本不受支持");

    auto loaded = properties;
    next >> loaded.date;
    const bool month = kind == ControlKind::Month;
    if (month || version >= 2) next >> loaded.main_view;
    if (month || version >= 3) loaded.format = read_format(next);
    if (month && version >= 2) next >> loaded.show_header;

    properties = std::move(loaded);
    archive = next;
}

void save_properties(edk::archive_writer& archive, ControlKind kind, const SavedProperties& properties) {
    const auto format = std::string_view(properties.format);
    const auto text = format.substr(0, format.find('\0'));
    // 原库格式化文本使用四字节长度，按项目编码保存原始字节。
    archive << archive_version(kind) << properties.date << properties.main_view
            << edk::bytes_view{reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
    if (kind == ControlKind::Month) archive << properties.show_header;
}

} // namespace cncalendar
