#include "../library.hpp"

// 命令 60「纹理控制」

namespace {
    void implement(
        std::int32_t 纹理维数,
        std::int32_t 控制方式,
        edk::any_arg 控制值) {
        easygl::param(60, 纹理维数, 控制方式, 控制值);
    }
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "纹理维数",
        .m_szExplain = "参数值可以为以下常量：\r\n\t3552、#一维纹理； 3553、#二维纹理",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "控制方式",
        .m_szExplain = "参数值可以为以下常量：\r\n\t10240、#放大纹理滤波，当纹理被放大时所进行的滤波。控制值可以为以下常量：\r\n\t\t9728、#最近滤镜，插入的颜色为最接近纹理图像原像素点位置的颜色； \r\n\t\t9729、#线性滤镜，使用线性插值方式插入颜色；\r\n\t10241、#缩小纹理滤波，当纹理被缩小时所进行的滤波。控制值可以为以下常量：\r\n\t\t9728、#最近滤镜，插入的颜色为最接近纹理图像原像素点位置的颜色； \r\n\t\t9729、#线性滤镜，使用线性插值方式插入颜色；\r\n\t\t9984、#最近多贴图滤镜，使用最接近纹理原始尺寸的图像，再使用 #最近滤镜 进行滤波；\r\n\t\t9985、#多贴图线性内插滤镜，使用最接近纹理原始尺寸的图像，再使用 #线性滤镜 进行滤波；\r\n\t\t9986、#线性内插多贴图滤镜，使用最接近纹理原始尺寸的两张图像，再使用 #最近滤镜 对两张图像中进行滤波，最后取两张图像的平均值；\r\n\t\t9987、#内插多贴图的线性内插滤镜，使用最接近纹理原始尺寸的两张图像，再使用 #线性滤镜 对两张图像中进行滤波，最后取两张图像的平均值；\r\n\t10242、#S向纹理约束，控制值可以为以下常量：\r\n\t\t10496、#纹理插值约束，纹理的坐标值被约束在[0，1]之间；\r\n\t\t10497、#纹理重复约束，允许纹理图片出现重复；\r\n\t10243、#T向纹理约束，控制值可以为以下常量：\r\n\t\t10496、#纹理插值约束，纹理的坐标值被约束在[0，1]之间；\r\n\t\t10497、#纹理重复约束，允许纹理图片出现重复",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "控制值",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveAllType,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "纹理控制",
    .m_szEgName = "glTexParameter",
    .m_szExplain = nullptr,
    .m_shtCategory = 7,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(OPenGL, 60, opengl__glTexParameterf,
    edk::detail::invoke_thunk<&implement>, command)
