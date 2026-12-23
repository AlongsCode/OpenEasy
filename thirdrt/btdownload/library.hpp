#pragma once
#include <edk.hpp>
#include "bt.hpp"
namespace abi = edk::abi;
namespace bt {
void dispatch(int slot, abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept;
template<int Slot>
void command(abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept {
    dispatch(Slot, result, argc, args);
}
}
