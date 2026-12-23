// 委托共享前端 eobjparse::program::ReindexHandlerBlocks 重建子程序全部 5 张索引与引用表。
#include "easyc/program/model.hpp"
#include "easyc/program/statement.hpp"

#include <cstring>

namespace easyc::program {

bool ReindexHandlerCode(HandlerCode& code) {
    eobjparse::program::HandlerBlocks<eobjparse::bytes> blocks;
    if (!code.statements.empty())
        blocks.statements.assign(code.statements.data(), code.statements.size());
    if (!eobjparse::program::ReindexHandlerBlocks(blocks))
        return false;

    auto copyBack = [](edk::bytes& dst, const eobjparse::bytes& src) {
        dst.clear();
        if (!src.empty())
            dst.append(src.data(), src.size());
    };
    copyBack(code.statementOffsets, blocks.statementOffsets);
    copyBack(code.blocks, blocks.blocks);
    copyBack(code.callReferences, blocks.callReferences);
    copyBack(code.variableReferences, blocks.variableReferences);
    copyBack(code.constantReferences, blocks.constantReferences);

    code.offsets.resize(code.statementOffsets.size() / sizeof(u32));
    if (!code.offsets.empty())
        std::memcpy(code.offsets.data(), code.statementOffsets.data(), code.statementOffsets.size());
    return true;
}

} // namespace easyc::program
