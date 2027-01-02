#pragma once
#ifndef EDK_IMAGE_HPP
#define EDK_IMAGE_HPP

// 跨平台图像解码器入口（基于内置 stb_image.h 及自带 ICO/CUR/PCX 解码与 BMP 编码），格式码 0..8 对应原版 GetPicDataType。
// 编译模式：
//   - 单 TU 模式：全工程仅一个 .cpp 在 include 前定义 EDK_IMAGE_IMPLEMENTATION
//   - 纯头文件模式：include 前定义 EDK_IMAGE_HEADER_ONLY（解码函数使用内部链接，避免静态库符号冲突）

#include "detail/image_types.hpp"

#if defined(EDK_IMAGE_IMPLEMENTATION) || defined(EDK_IMAGE_HEADER_ONLY)
#include "detail/image_decode_impl.hpp"
#endif

#endif // EDK_IMAGE_HPP
