#include "../library.hpp"

EDK_DEFINE_CONST_NUM(OPenGL, 0,
    "GL_画入窗口的像素格式", "PFD_DRAW_TO_WINDOW", 4.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 1,
    "GL_支持GDI像素格式", "PFD_SUPPORT_GDI", 16.0, "与#双缓存像素格式互斥");
EDK_DEFINE_CONST_NUM(OPenGL, 2,
    "GL_支持OPENGL像素格式", "PFD_SUPPORT_OPENGL", 32.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 3,
    "GL_双缓存像素格式", "PFD_DOUBLEBUFFER", 1.0, "与#支持GDI像素格式互斥");
EDK_DEFINE_CONST_NUM(OPenGL, 4,
    "GL_观察矩阵", "GL_MODELVIEW", 5888.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 5,
    "GL_投影矩阵", "GL_PROJECTION", 5889.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 6,
    "GL_纹理矩阵", "GL_TEXTURE", 5890.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 7,
    "GL_点集", "GL_POINTS", 0.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 8,
    "GL_线段", "GL_LINES", 1.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 9,
    "GL_闭合线段", "GL_LINE_LOOP", 2.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 10,
    "GL_连续线段", "GL_LINE_STRIP", 3.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 11,
    "GL_三角形", "GL_TRIANGLES", 4.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 12,
    "GL_连续三角形", "GL_TRIANGLE_STRIP", 5.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 13,
    "GL_扇形三角形", "GL_TRIANGLE_FAN", 6.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 14,
    "GL_四边形", "GL_QUADS", 7.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 15,
    "GL_连续四边形", "GL_QUAD_STRIP", 8.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 16,
    "GL_凸多边形", "GL_POLYGON", 9.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 17,
    "GL_顺时针", "GL_CW", 2304.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 18,
    "GL_逆时针", "GL_CCW", 2305.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 19,
    "GL_零号裁剪面", "GL_CLIP_PLANE0", 12288.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 20,
    "GL_一号裁剪面", "GL_CLIP_PLANE1", 12289.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 21,
    "GL_二号裁剪面", "GL_CLIP_PLANE2", 12290.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 22,
    "GL_三号裁剪面", "GL_CLIP_PLANE3", 12291.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 23,
    "GL_四号裁剪面", "GL_CLIP_PLANE4", 12292.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 24,
    "GL_五号裁剪面", "GL_CLIP_PLANE5", 12293.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 25,
    "GL_正面", "GL_FRONT", 1028.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 26,
    "GL_背面", "GL_BACK", 1029.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 27,
    "GL_正面和背面", "GL_FRONT_AND_BACK", 1032.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 28,
    "GL_点", "GL_POINT", 6912.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 29,
    "GL_线", "GL_LINE", 6913.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 30,
    "GL_面", "GL_FILL", 6914.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 31,
    "GL_透视修正质量", "GL_PERSPECTIVE_CORRECTION_HINT", 3152.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 32,
    "GL_点质量", "GL_POINT_SMOOTH_HINT", 3153.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 33,
    "GL_线质量", "GL_LINE_SMOOTH_HINT", 3154.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 34,
    "GL_多边形质量", "GL_POLYGON_SMOOTH_HINT", 3155.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 35,
    "GL_雾质量", "GL_FOG_HINT", 3156.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 36,
    "GL_不考虑", "GL_DONT_CARE", 4352.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 37,
    "GL_快速", "GL_FASTEST", 4353.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 38,
    "GL_最佳", "GL_NICEST", 4354.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 39,
    "GL_失效", "GL_NEVER", 512.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 40,
    "GL_小于", "GL_LESS", 513.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 41,
    "GL_等于", "GL_EQUAL", 514.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 42,
    "GL_小于等于", "GL_LEQUAL", 515.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 43,
    "GL_大于", "GL_GREATER", 516.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 44,
    "GL_不等于", "GL_NOTEQUAL", 517.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 45,
    "GL_大于等于", "GL_GEQUAL", 518.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 46,
    "GL_有效", "GL_ALWAYS", 519.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 47,
    "GL_保持当前值", "GL_KEEP", 7680.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 48,
    "GL_替换当前值", "GL_REPLACE", 7681.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 49,
    "GL_增加当前值", "GL_INCR", 7682.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 50,
    "GL_减去当前值", "GL_DECR", 7683.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 51,
    "GL_倒置当前值", "GL_INVERT", 5386.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 52,
    "GL_源值颜色比例", "GL_SRC_COLOR", 768.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 53,
    "GL_源值颜色比例反", "GL_ONE_MINUS_SRC_COLOR", 769.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 54,
    "GL_源值通道比例", "GL_SRC_ALPHA", 770.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 55,
    "GL_源值通道比例反", "GL_ONE_MINUS_SRC_ALPHA", 771.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 56,
    "GL_目标值通道比例", "GL_DST_ALPHA", 772.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 57,
    "GL_目标值通道比例反", "GL_ONE_MINUS_DST_ALPHA", 773.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 58,
    "GL_目标值颜色比例", "GL_DST_COLOR", 774.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 59,
    "GL_目标值颜色比例反", "GL_ONE_MINUS_DST_COLOR", 775.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 60,
    "GL_源值饱和通道", "GL_SRC_ALPHA_SATURATE", 776.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 61,
    "GL_获取缓存", "GL_ACCUM", 256.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 62,
    "GL_载入缓存", "GL_LOAD", 257.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 63,
    "GL_返回缓存", "GL_RETURN", 258.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 64,
    "GL_缩放缓存", "GL_MULT", 259.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 65,
    "GL_加入缓存", "GL_ADD", 260.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 66,
    "GL_深度缓存位", "GL_DEPTH_BUFFER_BIT", 256.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 67,
    "GL_累积缓存位", "GL_ACCUM_BUFFER_BIT", 512.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 68,
    "GL_模板缓存位", "GL_STENCIL_BUFFER_BIT", 1024.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 69,
    "GL_颜色缓存位", "GL_COLOR_BUFFER_BIT", 16384.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 70,
    "GL_通道测试", "GL_ALPHA_TEST", 3008.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 71,
    "GL_混合测试", "GL_BLEND", 3042.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 72,
    "GL_材质颜色", "GL_COLOR_MATERIAL", 2903.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 73,
    "GL_深度测试", "GL_DEPTH_TEST", 2929.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 74,
    "GL_雾", "GL_FOG", 2912.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 75,
    "GL_光照", "GL_LIGHTING", 2896.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 76,
    "GL_线型", "GL_LINE_STIPPLE", 2852.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 77,
    "GL_单位法向量", "GL_NORMALIZE", 2977.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 78,
    "GL_精选面", "GL_CULL_FACE", 2884.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 79,
    "GL_图案填充", "GL_POLYGON_STIPPLE", 2882.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 80,
    "GL_裁剪测试", "GL_SCISSOR_TEST", 3089.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 81,
    "GL_模板测试", "GL_STENCIL_TEST", 2960.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 82,
    "GL_一维纹理", "GL_TEXTURE_1D", 3552.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 83,
    "GL_二维纹理", "GL_TEXTURE_2D", 3553.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 84,
    "GL_生成S向纹理", "GL_TEXTURE_GEN_S", 3168.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 85,
    "GL_生成T向纹理", "GL_TEXTURE_GEN_T", 3169.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 86,
    "GL_零号光源", "GL_LIGHT0", 16384.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 87,
    "GL_一号光源", "GL_LIGHT1", 16385.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 88,
    "GL_二号光源", "GL_LIGHT2", 16386.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 89,
    "GL_三号光源", "GL_LIGHT3", 16387.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 90,
    "GL_四号光源", "GL_LIGHT4", 16388.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 91,
    "GL_五号光源", "GL_LIGHT5", 16389.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 92,
    "GL_六号光源", "GL_LIGHT6", 16390.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 93,
    "GL_七号光源", "GL_LIGHT7", 16391.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 94,
    "GL_环境光", "GL_AMBIENT", 4608.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 95,
    "GL_漫反射光", "GL_DIFFUSE", 4609.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 96,
    "GL_镜面光", "GL_SPECULAR", 4610.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 97,
    "GL_光源位置", "GL_POSITION", 4611.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 98,
    "GL_光源聚光方向", "GL_SPOT_DIRECTION", 4612.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 99,
    "GL_光源聚光指数", "GL_SPOT_EXPONENT", 4613.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 100,
    "GL_点光源聚光截止角", "GL_SPOT_CUTOFF", 4614.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 101,
    "GL_常量衰减", "GL_CONSTANT_ATTENUATION", 4615.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 102,
    "GL_线形衰减", "GL_LINEAR_ATTENUATION", 4616.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 103,
    "GL_二次方衰减", "GL_QUADRATIC_ATTENUATION", 4617.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 104,
    "GL_光源观察点模式", "GL_LIGHT_MODEL_LOCAL_VIEWER", 2897.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 105,
    "GL_双面光模式", "GL_LIGHT_MODEL_TWO_SIDE", 2898.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 106,
    "GL_全局光模式", "GL_LIGHT_MODEL_AMBIENT", 2899.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 107,
    "GL_散射光", "GL_EMISSION", 5632.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 108,
    "GL_亮光", "GL_SHININESS", 5633.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 109,
    "GL_环境光和漫反射光", "GL_AMBIENT_AND_DIFFUSE", 5634.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 110,
    "GL_颜色索引", "GL_COLOR_INDEXES", 5635.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 111,
    "GL_雾索引", "GL_FOG_INDEX", 2913.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 112,
    "GL_雾密度", "GL_FOG_DENSITY", 2914.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 113,
    "GL_雾起点", "GL_FOG_START", 2915.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 114,
    "GL_雾终点", "GL_FOG_END", 2916.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 115,
    "GL_雾模式", "GL_FOG_MODE", 2917.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 116,
    "GL_线性", "GL_LINEAR", 9729.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 117,
    "GL_雾颜色", "GL_FOG_COLOR", 2918.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 118,
    "GL_雾模式1", "GL_EXP", 2048.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 119,
    "GL_雾模式2", "GL_EXP2", 2049.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 120,
    "GL_平坦", "GL_FLAT", 7424.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 121,
    "GL_光滑", "GL_SMOOTH", 7425.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 122,
    "GL_纹理插值约束", "GL_CLAMP", 10496.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 123,
    "GL_纹理重复约束", "GL_REPEAT", 10497.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 124,
    "GL_放大纹理滤波", "GL_TEXTURE_MAG_FILTER", 10240.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 125,
    "GL_缩小纹理滤波", "GL_TEXTURE_MIN_FILTER", 10241.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 126,
    "GL_S向纹理约束", "GL_TEXTURE_WRAP_S", 10242.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 127,
    "GL_T向纹理约束", "GL_TEXTURE_WRAP_T", 10243.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 128,
    "GL_最近滤镜", "GL_NEAREST", 9728.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 129,
    "GL_线性滤镜", "GL_LINEAR", 9729.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 130,
    "GL_最近多贴图滤镜", "GL_NEAREST_MIPMAP_NEAREST", 9984.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 131,
    "GL_多贴图线性内插滤镜", "GL_LINEAR_MIPMAP_NEAREST", 9985.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 132,
    "GL_线性内插多贴图滤镜", "GL_NEAREST_MIPMAP_LINEAR", 9986.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 133,
    "GL_内插多贴图的线性内插滤镜", "GL_LINEAR_MIPMAP_LINEAR", 9987.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 134,
    "GL_单个颜色索引", "GL_COLOR_INDEX", 6400.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 135,
    "GL_模板索引", "GL_STENCIL_INDEX", 6401.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 136,
    "GL_红色分量", "GL_RED", 6403.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 137,
    "GL_绿色分量", "GL_GREEN ", 6404.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 138,
    "GL_蓝色分量", "GL_BLUE", 6405.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 139,
    "GL_混合通道分量", "GL_ALPHA", 6406.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 140,
    "GL_红绿蓝分量", "GL_RGB", 6407.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 141,
    "GL_红绿蓝混合通道分量", "GL_RGBA", 6408.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 142,
    "GL_亮度", "GL_LUMINANCE", 6409.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 143,
    "GL_亮度和混合通道分量", "GL_LUMINANCE_ALPHA", 6410.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 144,
    "GL_纹理映射模式", "GL_TEXTURE_ENV_MODE", 8704.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 145,
    "GL_纹理映射颜色", "GL_TEXTURE_ENV_COLOR", 8705.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 146,
    "GL_调节处理", "GL_MODULATE", 8448.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 147,
    "GL_粘贴处理", "GL_DECAL", 8449.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 148,
    "GL_S分量", "GL_S", 8192.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 149,
    "GL_T分量", "GL_T", 8193.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 150,
    "GL_纹理生成模式", "GL_TEXTURE_GEN_MODE", 9472.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 151,
    "GL_模型平面", "GL_OBJECT_PLANE", 9473.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 152,
    "GL_观测平面", "GL_EYE_PLANE", 9474.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 153,
    "GL_观测线性插值", "GL_EYE_LINEAR", 9216.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 154,
    "GL_模型线性插值", "GL_OBJECT_LINEAR", 9217.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 155,
    "GL_纹理贴图形状", "GL_SPHERE_MAP", 9218.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 156,
    "GL_编译列表", "GL_COMPILE", 4864.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 157,
    "GL_编译并且执行列表", "GL_COMPILE_AND_EXECUTE", 4865.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 158,
    "GL_颜色类型", "GL_COLOR", 6144.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 159,
    "GL_深度类型", "GL_DEPTH", 6145.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 160,
    "GL_模板类型", "GL_STENCIL", 6146.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 161,
    "GL_光滑线", "GL_LINE_SMOOTH", 2848.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 162,
    "GL_光滑点", "GL_POINT_SMOOTH", 2832.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 163,
    "GL_曲线坐标", "GL_MAP1_VERTEX_3", 3479.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 164,
    "GL_曲面坐标", "GL_MAP2_VERTEX_3", 3511.0, nullptr);
EDK_DEFINE_CONST_NUM(OPenGL, 165,
    "GL_自动法向量", "GL_AUTO_NORMAL", 3456.0, nullptr);
