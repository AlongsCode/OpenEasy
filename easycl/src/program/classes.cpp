#include "easyc/program/classes.hpp"

#include <algorithm>

#include "edk/ids.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/statement.hpp"
#include "eobjparse/program/token.hpp"

namespace easyc::program
{

    namespace
    {

        constexpr std::string_view kInitializeName = "_初始化";
        constexpr std::string_view kDestroyName = "_销毁";

        // 原版 4E9860：有实体的方法 = 语句流里至少一条带调用前缀的行；注释/空行（库号 0xFFFF）不算。
        // 语句流解码不了时保守当成"有实体"——构造/析构不能被静默丢掉。
        bool HandlerHasBody(const Handler &handler, text::Charset charset, const IdMap *idMap)
        {
            auto decoded = DecodeHandlerStatements(handler, charset, idMap);
            if (!decoded)
                return true;
            for (const auto &statement : *decoded)
            {
                switch (static_cast<eobjparse::program::Token>(statement.tag))
                {
                case eobjparse::program::Token::CallStatement:
                    if (statement.library == 0xFFFF)
                        continue;
                    return true;
                case eobjparse::program::Token::IfStatement:
                case eobjparse::program::Token::IfTrueStatement:
                case eobjparse::program::Token::CaseStatement:
                case eobjparse::program::Token::LoopBegin:
                case eobjparse::program::Token::LoopTail:
                    return true;
                default:
                    break;
                }
            }
            return false;
        }

    } // namespace

    ClassModel ClassModel::Build(const ProgramModel &model, text::Charset charset,
                                 const std::map<u32, std::string> *externalPackageHandlers)
    {
        ClassModel result;
        std::map<u32, const Handler *> handlers;
        for (const auto &handler : model.handlers)
        {
            handlers.emplace(handler.id, &handler);
            result.handlerNames_.emplace(handler.id, handler.name);
        }
        std::map<u32, const Assembly *> classes;
        for (const auto &assembly : model.assemblies)
            if (assembly.IsClass())
                classes.emplace(assembly.id, &assembly);

        for (const auto &[classId, assembly] : classes)
        {
            ClassInfo info;
            info.classId = classId;
            info.name = assembly->name;
            info.baseClass = assembly->baseClass;

            // 自身 → 根；遇到断链/环就停（的防环逻辑）。
            const Assembly *current = assembly;
            while (current)
            {
                info.chain.push_back(current->id);
                const u32 base = current->baseClass;
                if (base == 0 || base == 0xFFFFFFFFu)
                    break;
                const auto found = classes.find(base);
                if (found == classes.end())
                    break;
                if (std::find(info.chain.begin(), info.chain.end(), base) != info.chain.end())
                    break; // 环：保留已走到的链，不再上溯
                current = found->second;
            }

            // 根 → 派生：基类方法先入表，派生同名覆盖槽里的 id（继承即重载）。
            for (auto it = info.chain.rbegin(); it != info.chain.rend(); ++it)
            {
                const Assembly *item = classes.at(*it);
                const bool ownClass = (*it == classId);
                for (const u32 memberId : item->members)
                {
                    const auto found = handlers.find(memberId);
                    if (found == handlers.end())
                        continue;
                    const std::string_view name = found->second->name;
                    if (name == kInitializeName || name == kDestroyName)
                    {
                        // 只有本类自己的、有实体的 _初始化/_销毁 才记槽（继承的由调用链处理）；
                        // 易包外部类的 _初始化/_销毁 在配套 .ec 中体已清空，但实装位于 .epk，视作有实体。
                        const bool hasExternalBody =
                            externalPackageHandlers != nullptr &&
                            externalPackageHandlers->contains(memberId) &&
                            !externalPackageHandlers->at(memberId).empty();
                        if (ownClass && (hasExternalBody || HandlerHasBody(*found->second, charset, model.FindHandlerIdMap(memberId))))
                        {
                            if (name == kInitializeName)
                                info.initializeId = memberId;
                            else
                                info.destroyId = memberId;
                        }
                        continue;
                    }
                    const auto existing =
                        std::find_if(info.methods.begin(), info.methods.end(),
                                     [&](const ClassMethod &method)
                                     { return method.name == name; });
                    if (existing == info.methods.end())
                        info.methods.push_back(ClassMethod{std::string(name), memberId});
                    else
                        existing->handlerId = memberId;
                }
            }

            result.byId_.emplace(classId, result.classes_.size());
            result.byLow24_.emplace(classId & edk::ids::kLow24Mask, result.classes_.size());
            result.classes_.push_back(std::move(info));
        }
        return result;
    }

    const ClassInfo *ClassModel::Find(u32 classId) const
    {
        if (const auto found = byId_.find(classId); found != byId_.end())
            return &classes_[found->second];
        if (const auto found = byLow24_.find(classId & edk::ids::kLow24Mask); found != byLow24_.end())
            return &classes_[found->second];
        return nullptr;
    }

    std::string_view ClassModel::HandlerName(u32 handlerId) const
    {
        const auto found = handlerNames_.find(handlerId);
        return found == handlerNames_.end() ? std::string_view() : found->second;
    }

    std::vector<u32> ClassModel::SameNameMethods(u32 handlerId) const
    {
        std::vector<u32> result;
        const std::string_view name = HandlerName(handlerId);
        if (!name.empty())
        {
            for (const auto &info : classes_)
                for (const auto &method : info.methods)
                    if (method.name == name)
                        result.push_back(method.handlerId);
        }
        if (std::find(result.begin(), result.end(), handlerId) == result.end())
            result.push_back(handlerId);
        return result;
    }

    std::vector<u32> ClassModel::VirtualTargets(u32 receiverClass, u32 handlerId) const
    {
        std::vector<u32> result;
        const ClassInfo *receiver = Find(receiverClass);
        const std::string_view name = HandlerName(handlerId);
        if (!receiver || name.empty())
        {
            result.push_back(handlerId);
            return result;
        }
        // receiverClass 的派生类（含自身）才可能成为运行期接收者。
        for (const auto &info : classes_)
        {
            if (std::find(info.chain.begin(), info.chain.end(), receiver->classId) == info.chain.end())
                continue;
            for (const auto &method : info.methods)
                if (method.name == name)
                    result.push_back(method.handlerId);
        }
        if (result.empty())
            result.push_back(handlerId);
        return result;
    }

    std::vector<u32> ClassModel::ConstructorChain(u32 classId) const
    {
        std::vector<u32> result;
        const ClassInfo *info = Find(classId);
        if (!info)
            return result;
        for (auto it = info->chain.rbegin(); it != info->chain.rend(); ++it)
        { // 基类 → 派生
            const ClassInfo *item = Find(*it);
            if (item && item->initializeId != 0)
                result.push_back(item->initializeId);
        }
        return result;
    }

    std::vector<u32> ClassModel::DestructorChain(u32 classId) const
    {
        std::vector<u32> result;
        const ClassInfo *info = Find(classId);
        if (!info)
            return result;
        for (const u32 chainId : info->chain)
        { // 派生 → 基类
            const ClassInfo *item = Find(chainId);
            if (item && item->destroyId != 0)
                result.push_back(item->destroyId);
        }
        return result;
    }

} // namespace easyc::program
