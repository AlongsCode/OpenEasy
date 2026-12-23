#include <edk/abi.hpp>
#include <atomic>
#include <cstdint>

namespace abi = edk::abi;
using Value = abi::mdata_inf;

extern "C" void ethread_fnCreateBeginThread(Value*, int, Value*);
extern "C" void ethread_fnWaitThread(Value*, int, Value*);
extern "C" void ethread_fnCloseThreadHandle(Value*, int, Value*);

static std::atomic<unsigned> seen{0};

static std::uintptr_t worker(std::uintptr_t param) {
    seen.fetch_or(1u << param);
    return 0;
}

int main() {
    std::uintptr_t handles[4]{};
    Value result{};
    for (int i = 0; i < 4; ++i) {
        Value args[3]{};
        args[0].m_dtDataType = abi::sdt_sub_ptr;
        args[0].m_dwSubCodeAdr = reinterpret_cast<std::uintptr_t>(&worker);
        args[1].m_dtDataType = abi::sdt_int;
        args[1].m_int = i;
        args[2].m_dtDataType = abi::sdt_ptr;
        args[2].m_pUintptr = &handles[i];
        ethread_fnCreateBeginThread(&result, 3, args);
        if (!result.m_bool || !handles[i]) return 1;
    }
    for (auto handle : handles) {
        Value args[2]{};
        args[0].m_dtDataType = abi::sdt_ptr;
        args[0].m_uintptr = handle;
        args[1].m_dtDataType = abi::sdt_int;
        args[1].m_int = 5000;
        ethread_fnWaitThread(&result, 2, args);
        if (!result.m_bool) return 2;
        ethread_fnCloseThreadHandle(&result, 1, args);
        if (!result.m_bool) return 3;
    }
    return seen.load() == 15u ? 0 : 4;
}
