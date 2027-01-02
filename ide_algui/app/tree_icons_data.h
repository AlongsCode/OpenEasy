#pragma once

#include <cstddef>
#include <cstdint>

// 原创 EasyLens 16x16 暗色/亮色双套矢量超采样树图标（零第三方版权依赖）
namespace easycore_ide::tree_icons {

struct EmbeddedPng {
    const unsigned char* data;
    size_t size;
};

// 程序数据 (Dark, 658B)
extern const unsigned char kProgRootDark[658];
// 程序数据 (Light, 681B)
extern const unsigned char kProgRootLight[681];
// 程序集与类模块 (Dark, 548B)
extern const unsigned char kProgAsmGroupDark[548];
// 程序集与类模块 (Light, 543B)
extern const unsigned char kProgAsmGroupLight[543];
// 程序集 (Dark, 596B)
extern const unsigned char kProgAsmDark[596];
// 程序集 (Light, 631B)
extern const unsigned char kProgAsmLight[631];
// 类模块 (Dark, 627B)
extern const unsigned char kProgClassDark[627];
// 类模块 (Light, 576B)
extern const unsigned char kProgClassLight[576];
// 全局变量表 (Dark, 669B)
extern const unsigned char kProgGlobalDark[669];
// 全局变量表 (Light, 704B)
extern const unsigned char kProgGlobalLight[704];
// 自定义数据类型 (Dark, 580B)
extern const unsigned char kProgDataTypeDark[580];
// 自定义数据类型 (Light, 598B)
extern const unsigned char kProgDataTypeLight[598];
// DLL 命令表 (Dark, 602B)
extern const unsigned char kProgDllDark[602];
// DLL 命令表 (Light, 611B)
extern const unsigned char kProgDllLight[611];
// 窗口组 (Dark, 654B)
extern const unsigned char kProgFormGroupDark[654];
// 窗口组 (Light, 669B)
extern const unsigned char kProgFormGroupLight[669];
// 窗口 (Dark, 590B)
extern const unsigned char kProgFormDark[590];
// 窗口 (Light, 605B)
extern const unsigned char kProgFormLight[605];
// 常量表 (Dark, 690B)
extern const unsigned char kProgConstDark[690];
// 常量表 (Light, 679B)
extern const unsigned char kProgConstLight[679];
// 图片与声音资源 (Dark, 641B)
extern const unsigned char kProgResGroupDark[641];
// 图片与声音资源 (Light, 653B)
extern const unsigned char kProgResGroupLight[653];
// 图片资源 (Dark, 615B)
extern const unsigned char kProgResPicDark[615];
// 图片资源 (Light, 633B)
extern const unsigned char kProgResPicLight[633];
// 声音资源 (Dark, 627B)
extern const unsigned char kProgResSndDark[627];
// 声音资源 (Light, 625B)
extern const unsigned char kProgResSndLight[625];
// 模块引用表 (Dark, 738B)
extern const unsigned char kProgModGroupDark[738];
// 模块引用表 (Light, 730B)
extern const unsigned char kProgModGroupLight[730];
// 易模块 (Dark, 583B)
extern const unsigned char kProgModItemDark[583];
// 易模块 (Light, 587B)
extern const unsigned char kProgModItemLight[587];
// 通用文件夹 (Dark, 507B)
extern const unsigned char kProgFolderDark[507];
// 通用文件夹 (Light, 507B)
extern const unsigned char kProgFolderLight[507];
// 展开文件夹 (Dark, 629B)
extern const unsigned char kProgFolderOpenDark[629];
// 展开文件夹 (Light, 644B)
extern const unsigned char kProgFolderOpenLight[644];
// 支持库根节点 (Dark, 631B)
extern const unsigned char kLibRootDark[631];
// 支持库根节点 (Light, 637B)
extern const unsigned char kLibRootLight[637];
// 算术运算分类 (Dark, 593B)
extern const unsigned char kLibCmdCatDark[593];
// 算术运算分类 (Light, 610B)
extern const unsigned char kLibCmdCatLight[610];
// 数据库分类 (Dark, 618B)
extern const unsigned char kLibDbCatDark[618];
// 数据库分类 (Light, 609B)
extern const unsigned char kLibDbCatLight[609];
// 支持库命令 (Dark, 614B)
extern const unsigned char kLibCmdDark[614];
// 支持库命令 (Light, 644B)
extern const unsigned char kLibCmdLight[644];
// 数据类型组 (Dark, 644B)
extern const unsigned char kLibTypeGroupDark[644];
// 数据类型组 (Light, 647B)
extern const unsigned char kLibTypeGroupLight[647];
// 数据类型项 (Dark, 759B)
extern const unsigned char kLibTypeItemDark[759];
// 数据类型项 (Light, 788B)
extern const unsigned char kLibTypeItemLight[788];
// 成员方法 (Dark, 662B)
extern const unsigned char kLibMethodDark[662];
// 成员方法 (Light, 682B)
extern const unsigned char kLibMethodLight[682];
// 成员属性 (Dark, 541B)
extern const unsigned char kLibPropDark[541];
// 成员属性 (Light, 548B)
extern const unsigned char kLibPropLight[548];
// 子成员字段 (Dark, 444B)
extern const unsigned char kLibFieldDark[444];
// 子成员字段 (Light, 455B)
extern const unsigned char kLibFieldLight[455];
// 组件事件 (Dark, 479B)
extern const unsigned char kLibEventDark[479];
// 组件事件 (Light, 474B)
extern const unsigned char kLibEventLight[474];
// 常量组 (Dark, 708B)
extern const unsigned char kLibConstGroupDark[708];
// 常量组 (Light, 729B)
extern const unsigned char kLibConstGroupLight[729];
// 库常量项 (Dark, 537B)
extern const unsigned char kLibConstItemDark[537];
// 库常量项 (Light, 525B)
extern const unsigned char kLibConstItemLight[525];
// 流程控制 (Dark, 673B)
extern const unsigned char kLibCatFlowDark[673];
// 流程控制 (Light, 712B)
extern const unsigned char kLibCatFlowLight[712];
// 逻辑比较 (Dark, 625B)
extern const unsigned char kLibCatLogicDark[625];
// 逻辑比较 (Light, 626B)
extern const unsigned char kLibCatLogicLight[626];
// 位运算 (Dark, 549B)
extern const unsigned char kLibCatBitDark[549];
// 位运算 (Light, 575B)
extern const unsigned char kLibCatBitLight[575];
// 变量操作 (Dark, 610B)
extern const unsigned char kLibCatVarDark[610];
// 变量操作 (Light, 619B)
extern const unsigned char kLibCatVarLight[619];
// 数组操作 (Dark, 579B)
extern const unsigned char kLibCatArrayDark[579];
// 数组操作 (Light, 561B)
extern const unsigned char kLibCatArrayLight[561];
// 环境存取 (Dark, 642B)
extern const unsigned char kLibCatEnvDark[642];
// 环境存取 (Light, 751B)
extern const unsigned char kLibCatEnvLight[751];
// 拼音处理 (Dark, 670B)
extern const unsigned char kLibCatPinyinDark[670];
// 拼音处理 (Light, 702B)
extern const unsigned char kLibCatPinyinLight[702];
// 文本操作 (Dark, 340B)
extern const unsigned char kLibCatTextDark[340];
// 文本操作 (Light, 354B)
extern const unsigned char kLibCatTextLight[354];
// 字节集操作 (Dark, 811B)
extern const unsigned char kLibCatBytesDark[811];
// 字节集操作 (Light, 810B)
extern const unsigned char kLibCatBytesLight[810];
// 数值转换 (Dark, 615B)
extern const unsigned char kLibCatConvertDark[615];
// 数值转换 (Light, 609B)
extern const unsigned char kLibCatConvertLight[609];
// 时间操作 (Dark, 801B)
extern const unsigned char kLibCatTimeDark[801];
// 时间操作 (Light, 814B)
extern const unsigned char kLibCatTimeLight[814];
// 磁盘操作 (Dark, 510B)
extern const unsigned char kLibCatDiskDark[510];
// 磁盘操作 (Light, 540B)
extern const unsigned char kLibCatDiskLight[540];
// 文件读写 (Dark, 614B)
extern const unsigned char kLibCatFileDark[614];
// 文件读写 (Light, 663B)
extern const unsigned char kLibCatFileLight[663];
// 系统处理 (Dark, 575B)
extern const unsigned char kLibCatSystemDark[575];
// 系统处理 (Light, 588B)
extern const unsigned char kLibCatSystemLight[588];
// 媒体播放 (Dark, 658B)
extern const unsigned char kLibCatMediaDark[658];
// 媒体播放 (Light, 656B)
extern const unsigned char kLibCatMediaLight[656];
// 程序调试 (Dark, 650B)
extern const unsigned char kLibCatDebugDark[650];
// 程序调试 (Light, 644B)
extern const unsigned char kLibCatDebugLight[644];
// 网络通信 (Dark, 600B)
extern const unsigned char kLibCatNetDark[600];
// 网络通信 (Light, 615B)
extern const unsigned char kLibCatNetLight[615];
// 其他/杂项 (Dark, 745B)
extern const unsigned char kLibCatOtherDark[745];
// 其他/杂项 (Light, 752B)
extern const unsigned char kLibCatOtherLight[752];

} // namespace easycore_ide::tree_icons
