// 对象数据类型：0=机器识图(中文), 1=MachineVision(英文), 2=模型识图
#include "common.hpp"

using mv_lib::MvHandle;
using mv_lib::ModelHandle;
using mv_lib::TYPE_MV_CN;
using mv_lib::TYPE_MV_EN;
using mv_lib::TYPE_MODEL;

EDK_DEFINE_CLASS_CTOR(mvision, 0, TYPE_MV_CN, mv_cn, MvHandle)
EDK_DEFINE_CLASS_COPY(mvision, 1, TYPE_MV_CN, mv_cn, MvHandle)
EDK_DEFINE_CLASS_DTOR(mvision, 2, TYPE_MV_CN, mv_cn, MvHandle)
EDK_DEFINE_CLASS_TYPE(mvision, TYPE_MV_CN, "机器识图", "MachineVisionCn",
    "机器识图对象（中文方法名，保留英文别名）。包含截屏、找色、找图、点阵字库 OCR、键鼠模拟、窗口与叠加层及只读内存检索接口。",
    (std::array<std::int32_t, 0>{}))

EDK_DEFINE_CLASS_CTOR(mvision, 3, TYPE_MV_EN, mv_en, MvHandle)
EDK_DEFINE_CLASS_COPY(mvision, 4, TYPE_MV_EN, mv_en, MvHandle)
EDK_DEFINE_CLASS_DTOR(mvision, 5, TYPE_MV_EN, mv_en, MvHandle)
EDK_DEFINE_CLASS_TYPE(mvision, TYPE_MV_EN, "MachineVision", "MachineVision",
    "机器识图对象（英文原名方法，参数与“机器识图”一致）。",
    (std::array<std::int32_t, 0>{}))

EDK_DEFINE_CLASS_CTOR(mvision, 6, TYPE_MODEL, mv_ai, ModelHandle)
EDK_DEFINE_CLASS_COPY(mvision, 7, TYPE_MODEL, mv_ai, ModelHandle)
EDK_DEFINE_CLASS_DTOR(mvision, 8, TYPE_MODEL, mv_ai, ModelHandle)
EDK_DEFINE_CLASS_TYPE(mvision, TYPE_MODEL, "模型识图", "ModelVision",
    "模型识图对象，封装模型加载、目标检测、结果整理与高容错找图。",
    (std::array<std::int32_t, 0>{}))
