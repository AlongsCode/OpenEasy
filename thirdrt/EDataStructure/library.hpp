#pragma once

#include <edk.hpp>
#include "eds_core.hpp"

namespace abi = edk::abi;

namespace support_types {

// 类型 0「节点」
using ENode = edk_lib::edatastructure::ENode;

// 类型 1「链表」
using EList = edk_lib::edatastructure::EList;

// 类型 2「栈」
using EStack = edk_lib::edatastructure::EStack;

// 类型 3「队列」
using EQueue = edk_lib::edatastructure::EQueue;

// 类型 4「二叉树」
using EBiTree = edk_lib::edatastructure::EBiTree;

// 类型 5「树」
using ETree = edk_lib::edatastructure::ETree;

// 类型 6「表」
using Map = edk_lib::edatastructure::Map;

} // namespace support_types
