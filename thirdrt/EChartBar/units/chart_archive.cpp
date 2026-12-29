#include "chart.hpp"

namespace EChartBar {
namespace {
using P = Property;

// FNE 属性表顺序与旧档案顺序分别定义。
constexpr std::array bar{P::Border,
                         P::BorderColor,
                         P::Background,
                         P::BackgroundPicture,
                         P::Stretch,
                         P::ThreeD,
                         P::ShowTitle,
                         P::Title,
                         P::TitleFont,
                         P::TitleColor,
                         P::XUnit,
                         P::YUnit,
                         P::AxisFont,
                         P::AxisColor,
                         P::MaxY,
                         P::YTicks,
                         P::ShowLegend,
                         P::LegendFont,
                         P::LegendColor,
                         P::LegendCount,
                         P::ActiveLegend,
                         P::LegendLabel,
                         P::ActiveLegendColor,
                         P::CategoryCount,
                         P::ActiveCategory,
                         P::CategoryLabel,
                         P::Value,
                         P::Digits,
                         P::ShowValues,
                         P::Tooltip};
constexpr std::array line{P::Border,        P::BorderColor,
                          P::Background,    P::BackgroundPicture,
                          P::Stretch,       P::ShowTitle,
                          P::Title,         P::TitleFont,
                          P::TitleColor,    P::XUnit,
                          P::YUnit,         P::AxisFont,
                          P::AxisColor,     P::MaxY,
                          P::YTicks,        P::ShowLegend,
                          P::LegendFont,    P::LegendColor,
                          P::LegendCount,   P::ActiveLegend,
                          P::LegendLabel,   P::ActiveLegendColor,
                          P::CategoryCount, P::ActiveCategory,
                          P::CategoryLabel, P::Value,
                          P::Digits,        P::ShowValues,
                          P::Tooltip};
constexpr std::array pie{P::Border,
                         P::BorderColor,
                         P::Background,
                         P::BackgroundPicture,
                         P::Stretch,
                         P::ThreeD,
                         P::PieOutline,
                         P::ShowTitle,
                         P::Title,
                         P::TitleFont,
                         P::TitleColor,
                         P::XUnit,
                         P::PieThickness,
                         P::PieRatio,
                         P::ShowLegend,
                         P::LegendFont,
                         P::LegendColor,
                         P::LegendCount,
                         P::ActiveLegend,
                         P::LegendLabel,
                         P::ActiveLegendColor,
                         P::Value,
                         P::Digits};
std::span<const Property> properties(Kind kind) {
    switch (kind) {
    case Kind::Bar:
        return bar;
    case Kind::Pie:
        return pie;
    case Kind::Line:
        return line;
    }
    return {};
}

constexpr int max_series = 100;
constexpr COLORREF palette[] = {RGB(211, 68, 55), RGB(51, 117, 201), RGB(241, 179, 48),
                                RGB(67, 144, 84), RGB(133, 83, 167), RGB(31, 139, 153)};

struct Record {
    edk::archive_reader* in;
    edk::archive_writer* out;
    template <class T> void field(T& value) {
        if (in)
            *in >> value;
        else
            *out << value;
    }
    void text(std::string& value) {
        if (in) {
            edk::bytes raw;
            *in >> raw;
            if (raw.empty())
                value.clear();
            else
                value.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
        } else
            *out << edk::bytes_view(reinterpret_cast<const abi::byte_t*>(value.data()), value.size());
    }
    int count(size_t size, int max, size_t min_bytes = 0) {
        int n = static_cast<int>(size);
        field(n);
        if (n < 0 || n > max || (in && min_bytes && size_t(n) > in->remaining() / min_bytes))
            throw edk::archive_error("Invalid EChartBar archive count");
        return n;
    }
};
} // namespace

Chart::Chart(Kind type) : Unit({}), kind(type) {
    version = kind == Kind::Pie ? 2 : 4;
    props.resize(properties(kind).size(), 0);
    for (auto p : {P::Title, P::XUnit, P::YUnit, P::LegendLabel, P::CategoryLabel, P::Tooltip})
        if (int i = slot(p); i >= 0)
            props[i] = std::string{};
    for (auto p : {P::BackgroundPicture, P::TitleFont, P::AxisFont, P::LegendFont})
        if (int i = slot(p); i >= 0)
            props[i] = edk::bytes{};
    props[slot(P::Value)] = 0.0;
    for (auto p :
         {P::ShowTitle, P::ShowLegend, P::LegendCount, P::CategoryCount, P::ShowValues, P::PieOutline})
        if (int i = slot(p); i >= 0)
            num(i) = 1;
    for (auto p : {P::BorderColor, P::TitleColor, P::AxisColor, P::LegendColor})
        if (int i = slot(p); i >= 0)
            num(i) = GetSysColor(COLOR_WINDOWTEXT);
    if (kind != Kind::Pie) {
        num(slot(P::MaxY)) = 100;
        num(slot(P::YTicks)) = 10;
        label(P::Tooltip) = "${v}";
    }
    num(slot(P::Background)) = -16777216;
    resize(1, 1);
    values.front() = 10.0;
}

int Chart::slot(P p) const noexcept {
    auto table = properties(kind);
    auto it = std::find(table.begin(), table.end(), p);
    return it == table.end() ? -1 : int(it - table.begin());
}

int Chart::integer(P p) const {
    int i = slot(p);
    return i < 0 ? 0 : std::get<int>(props[i]);
}

std::string& Chart::label(P p) { return str(slot(p)); }

const edk::bytes& Chart::font_blob(P p) const {
    static const edk::bytes empty;
    int i = slot(p);
    return i < 0 ? empty : std::get<edk::bytes>(props[i]);
}

void Chart::archive_fields(edk::archive_reader* in, edk::archive_writer* out, std::initializer_list<P> list) {
    for (auto p : list)
        fields(in, out, {slot(p)});
}

void Chart::archive(edk::archive_reader* in, edk::archive_writer* out) {
    archive_version(in, out, kind == Kind::Pie ? 2 : 4);
    Record record{in, out};
    record.field(physical_width);
    record.field(physical_height);
    if (kind == Kind::Pie)
        archive_fields(in, out, {P::ShowTitle, P::ThreeD, P::Stretch, P::PieOutline, P::ShowLegend});
    else {
        archive_fields(in, out, {P::ShowTitle});
        if (kind == Kind::Bar)
            archive_fields(in, out, {P::ThreeD});
        archive_fields(in, out, {P::Stretch, P::YTicks, P::MaxY, P::ShowLegend});
    }

    int category_count = kind == Kind::Pie ? 1 : record.count(categories.size(), max_series);
    int legend_count = record.count(legends.size(), max_series, 4);
    if (kind == Kind::Pie)
        archive_fields(in, out, {P::PieThickness, P::PieRatio});
    if (in) {
        categories.resize(category_count);
        legends.resize(legend_count);
        num(slot(P::LegendCount)) = legend_count;
        if (kind != Kind::Pie)
            num(slot(P::CategoryCount)) = category_count;
    }
    for (auto& legend : legends)
        record.field(legend.color);
    archive_fields(in, out, {P::Border, P::BorderColor, P::Background, P::TitleColor, P::LegendColor});
    if (kind != Kind::Pie)
        archive_fields(in, out, {P::AxisColor});

    int value_count = record.count(values.size(), max_series * max_series, 8);
    if (in)
        values.resize(value_count);
    for (double& number : values)
        record.field(number);
    if (kind != Kind::Pie)
        for (auto& category : categories)
            record.text(category);
    for (auto& legend : legends)
        record.text(legend.title);

    const unsigned digits_version = kind == Kind::Pie ? 2 : 4;
    if (version >= digits_version)
        archive_fields(in, out, {P::Digits});
    archive_fields(in, out, {P::TitleFont});
    if (kind != Kind::Pie)
        archive_fields(in, out, {P::AxisFont});
    archive_fields(in, out, {P::LegendFont, P::BackgroundPicture, P::XUnit});
    if (kind != Kind::Pie)
        archive_fields(in, out, {P::YUnit});
    archive_fields(in, out, {P::Title});
    if (kind != Kind::Pie && version >= 3)
        archive_fields(in, out, {P::ShowValues});
    if (kind != Kind::Pie && version >= 4)
        archive_fields(in, out, {P::Tooltip});

    if (in && in->remaining())
        reserved(in, nullptr, in->remaining(), legacy_tail);
    if (out && !legacy_tail.empty())
        out->write_raw(legacy_tail);
}

void Chart::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    for (auto p : {P::Title, P::XUnit, P::YUnit, P::Tooltip})
        if (slot(p) >= 0)
            convert_string(label(p), fn, arg);
    for (auto& category : categories)
        convert_string(category, fn, arg);
    for (auto& legend : legends)
        convert_string(legend.title, fn, arg);
    for (auto p : {P::TitleFont, P::AxisFont, P::LegendFont})
        if (int i = slot(p); i >= 0)
            convert_font(blob(i), fn, arg);
}

size_t Chart::data_index(int category, int legend) const {
    return size_t(category) * legends.size() + size_t(legend);
}

double Chart::value(int category, int legend) const {
    if (size_t(category) >= categories.size() || size_t(legend) >= legends.size())
        return 0;
    size_t index = data_index(category, legend);
    return index < values.size() ? values[index] : 0;
}

void Chart::resize(int cat, int series) {
    cat = std::clamp(cat, 0, max_series);
    series = std::clamp(series, 0, max_series);
    std::vector<double> next(size_t(cat) * series);
    for (int x = 0; x < std::min(cat, int(categories.size())); ++x)
        for (int n = 0; n < std::min(series, int(legends.size())); ++n)
            next[size_t(x) * series + size_t(n)] = value(x, n);
    for (int n = int(legends.size()); n < series; ++n)
        legends.push_back({{}, palette[n % std::size(palette)]});
    legends.resize(series);
    categories.resize(cat);
    values.swap(next);
    num(slot(P::LegendCount)) = series;
    if (kind != Kind::Pie)
        num(slot(P::CategoryCount)) = cat;
}
} // namespace EChartBar
