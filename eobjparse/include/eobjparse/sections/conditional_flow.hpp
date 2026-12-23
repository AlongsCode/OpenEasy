#pragma once

#include "compile_conditions.hpp"

namespace eobjparse::sections {

// 源码行以待编译文本保留。IDE 预览和目标构建共用条件语法与首个命中规则。
class ConditionalFlow {
    struct Frame {
        bool parent, matched, fallback;
        std::size_t depth;
    };
    std::vector<Frame> frames_;
    bool active_ = true;

    static std::string_view trim(std::string_view s) {
        const auto first = s.find_first_not_of(" \t\r");
        return first == s.npos ? std::string_view{} :
            s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
    }

public:
    bool active() const { return active_; }
    bool empty() const { return frames_.empty(); }

    // 返回 true 表示本行是结构标记，不应生成运行时代码。
    std::expected<bool, std::string> consume(std::string_view line, const CompileConditions& cc,
                                             std::size_t depth = 0) {
        line = trim(line);
        if (!line.starts_with(".条件")) return false;
        for (std::string_view comment : {"'", "‘", "’", "//"})
            line = line.substr(0, line.find(comment));
        line = trim(line);
        const bool end = line == ".条件判断结束";
        const bool fallback = line == ".条件默认";
        const bool start = line.starts_with(".条件判断开始");
        bool value = false;
        if (!end && !fallback) {
            const std::string_view keyword = start ? ".条件判断开始" : ".条件判断";
            if (!line.starts_with(keyword)) return false;
            const auto expr = trim(line.substr(keyword.size()));
            if (!(expr.starts_with('(') || expr.starts_with("（")) ||
                !(expr.ends_with(')') || expr.ends_with("）")))
                return std::unexpected("条件判断需要括号内的启用条件");
            auto result = cc.Evaluate(expr);
            if (!result) return std::unexpected("条件判断表达式无效，" + result.error());
            value = *result;
        }
        if (start) {
            frames_.push_back({active_, value, false, depth});
            active_ = active_ && value;
        } else {
            if (frames_.empty()) return std::unexpected("缺少匹配的 .条件判断开始");
            auto& frame = frames_.back();
            if (frame.depth != depth) return std::unexpected("条件判断与其他流程块交叉，请先闭合内层流程");
            if (end) {
                active_ = frame.parent;
                frames_.pop_back();
            } else {
                if (frame.fallback) return std::unexpected(".条件默认 只能出现一次且必须放在最后");
                frame.fallback = fallback;
                active_ = frame.parent && !frame.matched && (fallback || value);
                frame.matched |= value;
            }
        }
        return true;
    }
};

} // namespace eobjparse::sections
