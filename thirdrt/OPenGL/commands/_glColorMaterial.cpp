#include "../library.hpp"

// 命令 55「设置材质颜色」

namespace {
    void implement(std::int32_t 应用面, std::int32_t 模式) {
        glColorMaterial(应用面, 模式);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 55, opengl__glColorMaterial, implement,
    (edk::command_desc{"设置材质颜色", "glColorMaterial",
        "使用当前颜色为材料的颜色。必须启用“#材质颜色”才有效，不使用的时候需要关闭。", 6}),
    edk::arg("应用面", "参数值可以为以下常量：\r\n\t1028、#正面；\r\n\t1029、#背面；\r\n\t1030、#正面和背面；\r\n"),
    edk::arg("模式", "参数值可以为以下常量：\r\n\t4608、#环境光；\r\n\t4609、#漫反射光；\r\n\t4610、#镜面光；\r\n\t5632、#散射光；\r\n\t5633、#亮光；\r\n\t5634、#环境光和漫反射光"))
