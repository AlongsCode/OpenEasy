#pragma once

// 类模型（e.exe 4EDEE0/430F90/4E9860/41D470）：沿 baseClass (+0x44) 展开扁平虚表，同名槽派生覆盖；
// _初始化/_销毁 不进虚表，仅记录本类含实体的构造/析构。

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "easyc/program/model.hpp"
#include "easyc/util/text.hpp"

namespace easyc::program {

struct ClassMethod {
    std::string name;   // 方法名（UTF-8）
    u32 handlerId = 0;  // 扁平表里的最终实现（同名覆盖后的 id）
};

struct ClassInfo {
    u32 classId = 0;
    std::string name;
    u32 baseClass = 0;                 // 0 / 0xFFFFFFFF = 无基类
    std::vector<u32> chain;            // 类自身 → 根（含自身）
    std::vector<ClassMethod> methods;  // 扁平方法表：根类顺序在前，派生新方法追加
    u32 initializeId = 0;              // 本类的 `_初始化`（有实体才算）
    u32 destroyId = 0;                 // 本类的 `_销毁`（有实体才算）
};

class ClassModel {
public:
    static ClassModel Build(const ProgramModel& model, text::Charset charset,
                            const std::map<u32, std::string>* externalPackageHandlers = nullptr);

    [[nodiscard]] const ClassInfo* Find(u32 classId) const;
    [[nodiscard]] bool IsClass(u32 id) const { return Find(id) != nullptr; }
    [[nodiscard]] const std::vector<ClassInfo>& Classes() const { return classes_; }

    [[nodiscard]] std::string_view HandlerName(u32 handlerId) const;

    // 同名方法槽在所有类里的实现（含自身）：虚拟调用可达性的保守边集合。
    [[nodiscard]] std::vector<u32> SameNameMethods(u32 handlerId) const;

    // receiverClass 的派生类（含自身）里，同名槽的最终实现。
    // 接收者类型未知或不是类时退化成 {handlerId}。
    [[nodiscard]] std::vector<u32> VirtualTargets(u32 receiverClass, u32 handlerId) const;

    // 构造链（基类→派生）/ 析构链（派生→基类）：原版 41D470 的调用顺序。
    [[nodiscard]] std::vector<u32> ConstructorChain(u32 classId) const;
    [[nodiscard]] std::vector<u32> DestructorChain(u32 classId) const;

private:
    std::vector<ClassInfo> classes_;
    std::map<u32, std::size_t> byId_;
    std::map<u32, std::size_t> byLow24_;
    std::map<u32, std::string> handlerNames_;
};

}  // namespace easyc::program
