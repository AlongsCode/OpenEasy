#include "library.hpp"
#include "spec_text.hpp"

#include <mutex>
#include <utility>

namespace edk_lib::spec {

namespace {

// 原版 spec.fne 限制每项属性不超过 10 字节（10 个 ASCII 字符或 5 个汉字）；
// UTF-8 环境下将单字节计为 1、多字节字符计为 2，使长度上限在 GBK 与 UTF-8 下一致。
[[nodiscard]] std::size_t measure_marker_width(std::string_view sv) noexcept {
    if (!edk::os::is_utf8_runtime()) {
        return sv.size();
    }
    std::size_t width = 0;
    std::size_t pos = 0;
    while (pos < sv.size()) {
        const std::size_t step = edk::text::utf8_char_bytes(sv, pos);
        width += (step > 1) ? 2u : 1u;
        pos += (step > 0) ? step : 1u;
    }
    return width;
}

[[nodiscard]] std::string replace_all_boundary_safe(
    std::string_view text, std::string_view from, std::string_view to) {
    if (from.empty() || text.empty()) {
        return std::string(text);
    }
    std::string out;
    out.reserve(text.size());
    std::size_t pos = 0;
    while (pos < text.size()) {
        if (pos + from.size() <= text.size() &&
            text.compare(pos, from.size(), from) == 0) {
            out.append(to);
            pos += from.size();
        } else {
            const std::size_t step = text_detail::next_char_step(text, pos);
            out.append(text.substr(pos, step));
            pos += step;
        }
    }
    return out;
}

[[nodiscard]] std::string replace_alternating_boundary_safe(
    std::string_view text,
    std::string_view marker,
    std::string_view left_rep,
    std::string_view right_rep) {
    if (marker.empty() || text.empty()) {
        return std::string(text);
    }
    std::string out;
    out.reserve(text.size() + 16);
    bool use_left = true;
    std::size_t pos = 0;
    while (pos < text.size()) {
        if (pos + marker.size() <= text.size() &&
            text.compare(pos, marker.size(), marker) == 0) {
            out.append(use_left ? left_rep : right_rep);
            use_left = !use_left;
            pos += marker.size();
        } else {
            const std::size_t step = text_detail::next_char_step(text, pos);
            out.append(text.substr(pos, step));
            pos += step;
        }
    }
    return out;
}

[[nodiscard]] bool is_placeholder_specifier(char ch) noexcept {
    return ch == 's' || ch == 'd' || ch == 'f' ||
           ch == 't' || ch == 'T' || ch == 'n' || ch == 'N';
}

struct get_text_state {
    std::mutex mtx;
    std::string double_quote = "`";
    std::string cn_left_quote = "~";
    std::string cn_right_quote = "~";
    std::string text_prefix = "%";
};

get_text_state& get_text_state_singleton() {
    static get_text_state instance;
    return instance;
}

} // namespace

get_text_settings get_text_settings_snapshot() {
    auto& state = get_text_state_singleton();
    std::lock_guard<std::mutex> lock(state.mtx);
    return {
        state.double_quote,
        state.cn_left_quote,
        state.cn_right_quote,
        state.text_prefix,
    };
}

bool set_text_settings(
    std::optional<std::string_view> double_quote,
    std::optional<std::string_view> cn_left_quote,
    std::optional<std::string_view> cn_right_quote,
    std::optional<std::string_view> text_prefix) {
    auto& state = get_text_state_singleton();
    std::lock_guard<std::mutex> lock(state.mtx);

    auto apply_one = [](std::string& dst, std::optional<std::string_view> src) -> bool {
        if (!src.has_value()) {
            return true;
        }
        if (measure_marker_width(*src) > 10u) {
            return false;
        }
        dst.assign(src->data(), src->size());
        return true;
    };

    const bool ok0 = apply_one(state.double_quote, double_quote);
    const bool ok1 = apply_one(state.cn_left_quote, cn_left_quote);
    const bool ok2 = apply_one(state.cn_right_quote, cn_right_quote);
    const bool ok3 = apply_one(state.text_prefix, text_prefix);
    return ok0 && ok1 && ok2 && ok3;
}

std::string format_get_text(
    const edk::abi::mdata_inf* args, std::int32_t argc) {
    if (!args || argc <= 0) {
        return {};
    }
    std::string text = text_detail::format_params_text(args, 1, /*quote_text=*/false);
    if (text.empty()) {
        return {};
    }

    const auto cfg = get_text_settings_snapshot();
    const std::string lquote = text_detail::localized_literal(L"“", "“");
    const std::string rquote = text_detail::localized_literal(L"”", "”");

    if (!cfg.double_quote.empty()) {
        text = replace_all_boundary_safe(text, cfg.double_quote, "\"");
    }

    if (cfg.cn_left_quote == cfg.cn_right_quote) {
        if (!cfg.cn_left_quote.empty()) {
            text = replace_alternating_boundary_safe(
                text, cfg.cn_left_quote, lquote, rquote);
        }
    } else {
        if (!cfg.cn_left_quote.empty()) {
            text = replace_all_boundary_safe(text, cfg.cn_left_quote, lquote);
        }
        if (!cfg.cn_right_quote.empty()) {
            text = replace_all_boundary_safe(text, cfg.cn_right_quote, rquote);
        }
    }

    if (!cfg.text_prefix.empty()) {
        std::string out;
        out.reserve(text.size() + 32);
        std::size_t next_param_idx = 1;
        std::size_t pos = 0;
        const std::size_t pfx_len = cfg.text_prefix.size();

        while (pos < text.size()) {
            if (pos + pfx_len < text.size() &&
                text.compare(pos, pfx_len, cfg.text_prefix) == 0) {
                const char spec_ch = text[pos + pfx_len];
                if (is_placeholder_specifier(spec_ch)) {
                    if (spec_ch == 'n') {
                        out.append("\r\n");
                    } else if (spec_ch == 'N') {
                        out.append("\r\n\r\n");
                    } else {
                        const std::size_t param_idx = next_param_idx++;
                        std::string val;
                        if (argc > 1 &&
                            text_detail::get_indexed_param_text(
                                args + 1, argc - 1, param_idx, val)) {
                            if (spec_ch == 't') {
                                out.push_back('"');
                                out.append(val);
                                out.push_back('"');
                            } else if (spec_ch == 'T') {
                                out.append(lquote);
                                out.append(val);
                                out.append(rquote);
                            } else {
                                out.append(val);
                            }
                        } else {
                            out.append(cfg.text_prefix);
                            out.push_back(spec_ch);
                        }
                    }
                    pos += pfx_len + 1;
                    continue;
                }
            }
            const std::size_t step = text_detail::next_char_step(text, pos);
            out.append(text.substr(pos, step));
            pos += step;
        }
        text = std::move(out);
    }

    return text;
}

} // namespace edk_lib::spec
