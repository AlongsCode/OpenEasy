#pragma once

#include "easyc/program/model.hpp"
#include <edk/runtime_identity.hpp>
#include <memory>
#include <vector>

namespace easyc::codegen {

inline u32 Win32Slot(const program::ProgramModel &model) {
    if (model.libraries.empty() ||
        edk::runtime::from_guid(model.libraries.front().guid) != edk::runtime::CoreKind::Ert)
        return 0;
    for (size_t i = 1; i < model.libraries.size(); ++i)
        if (edk::runtime::same_id(model.libraries[i].guid, edk::abi::kWin32LibraryGuid))
            return static_cast<u32>(i);
    return 0;
}

// 元数据归 FNE 所有，同一个进程可以同时编译库顺序不同的工程。所有调整仅作用于会话副本。
struct LibraryMetadata {
    edk::abi::lib_info info{};
    std::vector<edk::abi::lib_data_type_info> types;
    std::vector<std::vector<edk::abi::lib_data_type_element>> elements;
    std::vector<edk::abi::cmd_info> cmds;
    std::vector<std::vector<edk::abi::arg_info>> args;

    explicit LibraryMetadata(const edk::abi::lib_info &original) : info(original) {
        if (info.m_pDataType && info.m_nDataTypeCount > 0) {
            types.assign(info.m_pDataType, info.m_pDataType + info.m_nDataTypeCount);
            elements.resize(types.size());
            info.m_pDataType = types.data();
        }
        if (info.m_pBeginCmdInfo && info.m_nCmdCount > 0) {
            cmds.assign(info.m_pBeginCmdInfo, info.m_pBeginCmdInfo + info.m_nCmdCount);
            args.resize(cmds.size());
            info.m_pBeginCmdInfo = cmds.data();
        }
    }
    LibraryMetadata(const LibraryMetadata &) = delete;
    LibraryMetadata &operator=(const LibraryMetadata &) = delete;

    auto &editableArgs(size_t i) {
        auto &cmd = cmds[i];
        auto &copy = args[i];
        if (copy.empty() && cmd.m_pBeginArgInfo && cmd.m_nArgCount > 0) {
            copy.assign(cmd.m_pBeginArgInfo, cmd.m_pBeginArgInfo + cmd.m_nArgCount);
            cmd.m_pBeginArgInfo = copy.data();
        }
        return copy;
    }

    static std::unique_ptr<LibraryMetadata> forWin32(const edk::abi::lib_info &src, u32 slot) {
        if (!slot || !src.m_pBeginCmdInfo || !src.m_szGuid) return {};
        const auto relocate = [&](u32 type) {
            return edk::runtime::relocate_window_type(src.m_szGuid, type, slot);
        };
        std::unique_ptr<LibraryMetadata> copy;
        auto edit = [&]() -> LibraryMetadata & {
            if (!copy) copy = std::make_unique<LibraryMetadata>(src);
            return *copy;
        };
        for (int i = 0; i < src.m_nCmdCount; ++i) {
            const auto &cmd = src.m_pBeginCmdInfo[i];
            const u32 result = cmd.m_dtRetValType;
            if (auto type = relocate(result); type != result)
                edit().cmds[i].m_dtRetValType = type;
            if (!cmd.m_pBeginArgInfo || cmd.m_nArgCount <= 0 || cmd.m_nArgCount > 256 ||
                cmd.is_hidden() || cmd.is_error()) {
                continue;
            }
            for (int j = 0; j < cmd.m_nArgCount; ++j) {
                const u32 arg = cmd.m_pBeginArgInfo[j].m_dtType;
                if (auto type = relocate(arg); type != arg)
                    edit().editableArgs(i)[j].m_dtType = type;
            }
        }
        return copy;
    }
};

} // namespace easyc::codegen
