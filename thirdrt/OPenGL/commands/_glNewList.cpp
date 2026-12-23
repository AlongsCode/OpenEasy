#include "../library.hpp"

// 命令 68「开始创建列表」

namespace {
    void implement(std::int32_t 列表号, std::int32_t 列表模式) {
        glNewList(列表号, 列表模式);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 68, opengl__glNewList, implement,
    (edk::command_desc{"开始创建列表", "glNewList",
        nullptr, 8}),
    edk::arg("列表号", "可以直接指定列表号或者使用由“生成列表号”取得的返回值，必须是大于0的整数。"),
    edk::arg("列表模式", "参数值可以为以下常量：\r\n\t4864、#编译列表； \r\n\t4865、#编译并且执行列表"))
