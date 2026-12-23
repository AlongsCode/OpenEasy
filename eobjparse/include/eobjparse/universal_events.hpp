#pragma once

#include <span>
#include <string_view>

namespace eobjparse::universal {

// 窗体根无 FNE 组件类型，设计器与编译期共用同一套生命周期事件签名。
struct FormEventSpec {
    std::string_view name;
    std::string_view key;
    bool veto = false;
};

inline std::span<const FormEventSpec> form_events(bool page) {
    static constexpr FormEventSpec windowEvents[] = {
        {"创建完毕", "ready"},
        {"可否被关闭", "close-request", true},
    };
    static constexpr FormEventSpec pageEvents[] = {
        {"创建完毕", "ready"},
        {"即将显示", "will-show"},
        {"显示完毕", "did-show"},
        {"可否离开", "can-leave", true},
        {"即将销毁", "will-destroy"},
    };
    if (page) return pageEvents;
    return windowEvents;
}

} // namespace eobjparse::universal
